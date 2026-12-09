
// USB_MSC.c    USB Mass Storage Class    SCSI transparent command set over USB BOT. (BULK-only Transport)

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "USB_MSC.h"
#include "xHCI.h" // for XHCI_BULK_MAX_TRB_LENGTH

#include <string.h>
#include <stdlib.h>

#define BOT_CBW_SIG                 0x43425355u
#define BOT_CSW_SIG                 0x53425355u

#define SCSI_TEST_UNIT_READY        0x00u
#define SCSI_INQUIRY                0x12u
#define SCSI_REQUEST_SENSE          0x03u
#define SCSI_READ_CAPACITY10        0x25u
#define SCSI_READ10                 0x28u
#define SCSI_WRITE10                0x2Au
#define SCSI_SYNCHRONIZE_CACHE10    0x35u


typedef struct __attribute__((packed)) {
    uint32_t signature;
    uint32_t tag;
    uint32_t transfer_length;
    uint8_t flags;
    uint8_t lun;
    uint8_t cb_length;
    uint8_t cb[16];
} BOT_CBW;

typedef struct __attribute__((packed)) {
    uint32_t signature;
    uint32_t tag;
    uint32_t residue;
    uint8_t status;
} BOT_CSW;

_Static_assert(sizeof(BOT_CBW) == 31, "BOT_CBW must be exactly 31 bytes");
_Static_assert(sizeof(BOT_CSW) == 13, "BOT_CSW must be exactly 13 bytes");
//NOTE: assumes that the CPU is little-endian when sending and receiving the BOT structures.


static void put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static bool bulk_exact(USB_MSC *m, uint8_t ep, void *buffer, uint32_t length)
{
    uint32_t actual;

    actual = 0;

    if (m == NULL || m->bulk_transfer == NULL || buffer == NULL || length == 0)
    {
        return false;
    }

    if (!m->bulk_transfer(m->transport_context, ep, buffer, length, &actual))
    {
        return false;
    }

    return actual == length;
}

static bool bulk_data(USB_MSC *m, uint8_t ep, void *buffer, uint32_t length, uint32_t *actual_length)
{
    if (actual_length == NULL)
        return false;

    *actual_length = 0;

    if (m == NULL || m->bulk_transfer == NULL || buffer == NULL || length == 0)
    {
        return false;
    }

    return m->bulk_transfer(m->transport_context, ep, buffer, length, actual_length) && *actual_length <= length;
}

static USB_MSC_Status bot_command(USB_MSC *m, const uint8_t *cdb, uint8_t cdb_len, bool in, void *data, uint32_t bytes)
{
    BOT_CBW cbw;
    BOT_CSW csw;
    uint32_t data_actual;
    uint32_t tag;

    if (m == NULL || m->bulk_transfer == NULL || cdb == NULL || cdb_len == 0 || cdb_len > sizeof(cbw.cb) || (bytes != 0 && data == NULL))
    {
        return USB_MSC_ERR_INVALID;
    }

    tag = ++m->tag;

    memset(&cbw, 0, sizeof(cbw));

    cbw.signature = BOT_CBW_SIG;
    cbw.tag = tag;
    cbw.transfer_length = bytes;
    cbw.flags = in ? 0x80u : 0u;
    cbw.lun = 0u;
    cbw.cb_length = cdb_len;

    memcpy(cbw.cb, cdb, cdb_len);

    if (!bulk_exact(m, m->bulk_out_endpoint, &cbw, sizeof(cbw)))
        return USB_MSC_ERR_IO;

    if (bytes != 0)
    {
        data_actual = 0;

        if (!bulk_data(m, in ? m->bulk_in_endpoint : m->bulk_out_endpoint, data, bytes, &data_actual))
        {
            return USB_MSC_ERR_IO;
        }

        if (data_actual != bytes)
            return USB_MSC_ERR_IO;
    }

    memset(&csw, 0, sizeof(csw));

    if (!bulk_exact(m, m->bulk_in_endpoint, &csw, sizeof(csw)))
        return USB_MSC_ERR_IO;

    if (csw.signature != BOT_CSW_SIG || csw.tag != tag || csw.status > 2u || csw.residue > bytes)
    {
        return USB_MSC_ERR_IO;
    }

    if (csw.status == 2u)
        return USB_MSC_ERR_IO;

    if (csw.status == 1u)
        return USB_MSC_ERR_SCSI;

    if (csw.residue != 0u)
        return USB_MSC_ERR_IO;

    return USB_MSC_OK;
}

USB_MSC_Status usb_msc_init(USB_MSC *m, const USB_DEVICE *d, uint8_t iface, uint8_t in_ep, uint16_t in_mps,
                            uint8_t out_ep, uint16_t out_mps, USB_MSC_BulkTransfer transfer, void *ctx)
{
    uint8_t cdb[16];
    uint8_t data[36];
    uint8_t cap[8];

    USB_MSC_Status s;

    uint32_t last_lba;
    uint32_t block_size;

    if (!m || !d || !transfer || !(in_ep & 0x80u) || (out_ep & 0x80u) || !in_mps || !out_mps)
    {
        return USB_MSC_ERR_INVALID;
    }

    if (d->interface_class != USB_MSC_CLASS || d->interface_subclass != USB_MSC_SUBCLASS_SCSI || d->interface_protocol != USB_MSC_PROTOCOL_BOT)
    {
        return USB_MSC_ERR_UNSUPPORTED;
    }

    memset(m, 0, sizeof(*m));

    m->device = d;
    m->interface_number = iface;

    m->bulk_in_endpoint = in_ep;
    m->bulk_out_endpoint = out_ep;

    m->bulk_in_max_packet = in_mps;
    m->bulk_out_max_packet = out_mps;

    m->bulk_transfer = transfer;
    m->transport_context = ctx;
    m->writable = true;

    memset(cdb, 0, sizeof(cdb));

    cdb[0] = SCSI_INQUIRY;
    cdb[4] = sizeof(data);

    s = bot_command(m, cdb, 6u, true, data, sizeof(data));

    if (s != USB_MSC_OK)
    {
        return s;
    }

    memset(cdb, 0, sizeof(cdb));

    cdb[0] = SCSI_TEST_UNIT_READY;

    s = bot_command(m, cdb, 6u, true, NULL, 0u);

    if (s != USB_MSC_OK)
    {
        uint8_t sense_cdb[16];
        uint8_t sense[18];

        memset(sense_cdb, 0, sizeof(sense_cdb));

        sense_cdb[0] = SCSI_REQUEST_SENSE;
        sense_cdb[4] = sizeof(sense);

        (void)bot_command(m, sense_cdb, 6u, true, sense, sizeof(sense));

        return USB_MSC_ERR_NOT_READY;
    }

    memset(cdb, 0, sizeof(cdb));

    cdb[0] = SCSI_READ_CAPACITY10;

    s = bot_command(m, cdb, 10u, true, cap, sizeof(cap));

    if (s != USB_MSC_OK)
    {
        return s;
    }

    last_lba = get_be32(cap);
    block_size = get_be32(cap + 4);

    if (last_lba == 0xFFFFFFFFu || block_size < 512u || block_size > 4096u || (block_size & (block_size - 1u)))
    {
        return USB_MSC_ERR_UNSUPPORTED;
    }

    m->sector_count = (uint64_t)last_lba + 1u;
    m->sector_size = block_size;
    m->initialized = true;

    return USB_MSC_OK;
}

FAS_Status usb_msc_read_sectors(void *ctx, uint64_t lba, uint32_t count, void *buffer)
{
    USB_MSC *m = (USB_MSC *)ctx;
    uint8_t cdb[16];
    uint8_t *p = (uint8_t *)buffer;
    uint32_t max_sectors;
    uint32_t chunk;
    uint64_t bytes;

    if (!m || !m->initialized)
        return FAS_ERR_NOT_READY;

    if (!buffer || !count || lba > m->sector_count || count > m->sector_count - lba)
        return FAS_ERR_INVALID;

    if (lba > 0xFFFFFFFFull || lba + (uint64_t)count - 1u > 0xFFFFFFFFull)
        return FAS_ERR_UNSUPPORTED;

    max_sectors = XHCI_BULK_MAX_TRB_LENGTH / m->sector_size;    // TODO Bottleneck!

    if (!max_sectors)
        return FAS_ERR_UNSUPPORTED;

    while (count)
    {
        chunk = count > max_sectors ? max_sectors : count;
        bytes = (uint64_t)chunk * m->sector_size;

        if (bytes > 0xFFFFFFFFu)
            return FAS_ERR_INVALID;

        memset(cdb, 0, sizeof(cdb));
        cdb[0] = SCSI_READ10;
        put_be32(cdb + 2, (uint32_t)lba);
        cdb[7] = (uint8_t)(chunk >> 8);
        cdb[8] = (uint8_t)chunk;

        if (bot_command(m, cdb, 10u, true, p, (uint32_t)bytes) != USB_MSC_OK)
            return FAS_ERR_IO;

        lba += chunk;
        count -= chunk;
        p += (size_t)bytes;
    }

    return FAS_OK;
}

FAS_Status usb_msc_write_sectors(void *ctx, uint64_t lba, uint32_t count, const void *buffer)
{
    USB_MSC *m = (USB_MSC *)ctx;

    uint8_t cdb[16];
    uint64_t bytes;

    if (!m || !m->initialized)
    {
        return FAS_ERR_NOT_READY;
    }

    if (!m->writable)
    {
        return FAS_ERR_READ_ONLY;
    }

    if (!buffer || !count || lba > m->sector_count || count > m->sector_count - lba)
    {
        return FAS_ERR_INVALID;
    }

    if (count > USB_MSC_MAX_TRANSFER_SECTORS || lba > 0xFFFFFFFFull || count > 0xFFFFu)
    //if (lba > 0xFFFFFFFFull || lba + (uint64_t)count - 1u > 0xFFFFFFFFull)    BUG?
    {
        return FAS_ERR_UNSUPPORTED;
    }

    bytes = (uint64_t)count * m->sector_size;

    if (bytes > 0xFFFFFFFFu)
    {
        return FAS_ERR_INVALID;
    }

    memset(cdb, 0, sizeof(cdb));

    cdb[0] = SCSI_WRITE10;

    put_be32(cdb + 2, (uint32_t)lba);

    cdb[7] = (uint8_t)(count >> 8);
    cdb[8] = (uint8_t)count;

    return bot_command(m, cdb, 10u, false, (void *)buffer, (uint32_t)bytes) == USB_MSC_OK ? FAS_OK : FAS_ERR_IO;
}

static bool usb_msc_request_sense(USB_MSC *m, uint8_t *sense_key, uint8_t *asc, uint8_t *ascq)
{
    uint8_t cdb[16];
    uint8_t sense[18];
    USB_MSC_Status status;

    if (m == NULL || sense_key == NULL || asc == NULL || ascq == NULL)
    {
        return false;
    }

    memset(cdb, 0, sizeof(cdb));
    memset(sense, 0, sizeof(sense));

    cdb[0] = SCSI_REQUEST_SENSE;
    cdb[4] = sizeof(sense);

    status = bot_command(m, cdb, 6u, true, sense, sizeof(sense));

    if (status != USB_MSC_OK)
        return false;

    if ((sense[0] & 0x7Fu) != 0x70u && (sense[0] & 0x7Fu) != 0x71u && (sense[0] & 0x7Fu) != 0x72u && (sense[0] & 0x7Fu) != 0x73u)
    {
        return false;
    }

    if ((sense[0] & 0x7Fu) == 0x72u || (sense[0] & 0x7Fu) == 0x73u)
    {
        *sense_key = sense[1] & 0x0Fu;
        *asc = sense[2];
        *ascq = sense[3];
    }
    else
    {
        *sense_key = sense[2] & 0x0Fu;
        *asc = sense[12];
        *ascq = sense[13];
    }

    return true;
}

FAS_Status usb_msc_flush(void *ctx)
{
    USB_MSC *m = (USB_MSC *)ctx;
    uint8_t cdb[16];
    uint8_t sense_key;
    uint8_t asc;
    uint8_t ascq;
    USB_MSC_Status status;

    if (m == NULL || !m->initialized)
        return FAS_ERR_NOT_READY;

    if (!m->writable)
        return FAS_ERR_READ_ONLY;

    if (m->synchronize_cache_unsupported)
        return FAS_OK;

    memset(cdb, 0, sizeof(cdb));
    cdb[0] = SCSI_SYNCHRONIZE_CACHE10;

    status = bot_command(m, cdb, 10u, false, NULL, 0u);

    if (status == USB_MSC_OK)
        return FAS_OK;

    if (status == USB_MSC_ERR_SCSI)
    {
        if (usb_msc_request_sense(m, &sense_key, &asc, &ascq))
        {
            if (sense_key == 0x05u && (asc == 0x20u || (asc == 0x24u && ascq == 0x00u)))
            {
                m->synchronize_cache_unsupported = true;
                return FAS_OK;
            }
        }
    }

    return FAS_ERR_IO;
}

FAS_Status usb_msc_register_fas(USB_MSC *m, uint32_t *id)
{
    FAS_BlockDevice b;

    if (!m || !m->initialized || !id)
    {
        return FAS_ERR_INVALID;
    }

    memset(&b, 0, sizeof(b));

    b.context = m;
    b.read = usb_msc_read_sectors;
    b.write = usb_msc_write_sectors;
    b.flush = usb_msc_flush;

    b.sector_size = m->sector_size;
    b.sector_count = m->sector_count;
    b.writable = m->writable;

    return fas_register_device(&b, id);
}
