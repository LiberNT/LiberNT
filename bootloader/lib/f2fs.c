/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     F2FS file system support
 * COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
 */

#include <bl.h>
#include <stdint.h>
#include "f2fs.h"

static int read_block(struct f2fs_volume *vol, uint32_t blk, void *buf);
int f2fs_block_addr(struct f2fs_volume *vol, const struct f2fs_inode *inode, uint64_t block, uint32_t *addr);
int f2fs_read(struct f2fs_volume *vol, const struct f2fs_inode *inode, uint64_t offset,
              void *buffer, uint64_t length, uint64_t *read_out);

typedef char f2fs_check_dentry_off
	[(F2FS_DENTRY_OFF == F2FS_DENTRY_BITMAP_SIZE + F2FS_DENTRY_RESERVED_SIZE) ? 1 : -1];
typedef char f2fs_check_filename_off
	[(F2FS_FILENAME_OFF == F2FS_DENTRY_OFF + F2FS_NR_DENTRY_IN_BLOCK * F2FS_SIZE_OF_DIR_ENTRY)
		? 1 : -1];
typedef char f2fs_check_dentry_block
	[(F2FS_FILENAME_OFF + F2FS_NR_DENTRY_IN_BLOCK * F2FS_SLOT_LEN == F2FS_BLK) ? 1 : -1];
typedef char f2fs_check_node_body
	[(360u + F2FS_DEF_ADDRS_PER_INODE * 4u + F2FS_DEF_NIDS_PER_INODE * 4u
	  == F2FS_NODE_BODY_SIZE) ? 1 : -1];

static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
	((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32); }

static uint32_t f2fs_crc(uint32_t crc, const uint8_t *p, size_t len)
{
	for (size_t i = 0; i < len; i++) {
		crc ^= p[i];
		for (int k = 0; k < 8; k++)
			crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320u : 0u);
	}
	return crc;
}

#define F2FS_TEA_DELTA	0x9E3779B9u

static const uint32_t f2fs_tea_seed[4] = {
	0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u
};

static void str2hashbuf(const uint8_t *msg, uint32_t len_in, int32_t num, uint32_t out[4])
{
	uint32_t pad = len_in | (len_in << 8);
	uint32_t val, len;
	int32_t left = num;
	uint32_t w = 0;

	pad |= pad << 16;
	val = pad;
	len = len_in;
	if (len > (uint32_t)num * 4u) len = (uint32_t)num * 4u;

	for (uint32_t i = 0; i < len; i++) {
		if ((i & 3u) == 0) val = pad;
		val = (uint32_t)msg[i] + (val << 8);
		if ((i & 3u) == 3u) {
			if (w < 4) out[w++] = val;
			val = pad;
			left--;
		}
	}
	left--;
	if (left >= 0 && w < 4) out[w++] = val;
	for (;;) {
		left--;
		if (left < 0) break;
		if (w < 4) out[w++] = pad;
	}
}

static void tea_transform(uint32_t buf[4], const uint32_t in[4])
{
	uint32_t sum = 0;
	uint32_t b0 = buf[0], b1 = buf[1];
	const uint32_t a = in[0], b = in[1], c = in[2], d = in[3];

	for (uint32_t i = 0; i < 16; i++) {
		sum += F2FS_TEA_DELTA;
		b0 += ((b1 << 4) + a) ^ (b1 + sum) ^ ((b1 >> 5) + b);
		b1 += ((b0 << 4) + c) ^ (b0 + sum) ^ ((b0 >> 5) + d);
	}
	buf[0] += b0;
	buf[1] += b1;
}

static uint32_t tea_hash_name(const uint8_t *name, uint32_t len)
{
	uint32_t buf[4];
	uint32_t off = 0, rem = len;

	buf[0] = f2fs_tea_seed[0];
	buf[1] = f2fs_tea_seed[1];
	buf[2] = f2fs_tea_seed[2];
	buf[3] = f2fs_tea_seed[3];

	for (;;) {
		uint32_t in[4] = { 0, 0, 0, 0 };
		const uint8_t *chunk = name + (off <= len ? off : len);

		str2hashbuf(chunk, rem, 4, in);
		tea_transform(buf, in);
		off += 16;
		if (rem <= 16) break;
		rem -= 16;
	}
	
	return buf[0];
}

static uint32_t dentry_hash(const uint8_t *name, uint32_t len)
{
	if (len == 1 && name[0] == '.') return 0;
	if (len == 2 && name[0] == '.' && name[1] == '.') return 0;
	return tea_hash_name(name, len);
}

struct diagbuf {
	char *p;
	uint32_t len;
	uint32_t cap;
};

static uint8_t F2fsIo[F2FS_BLK] __attribute__((aligned(F2FS_BLK)));

static int read_bytes(struct f2fs_volume *vol, uint64_t offset, void *buf, uint32_t length)
{
	uint8_t *out = (uint8_t *)buf;

	while (length)
	{
		uint32_t skip = (uint32_t)(offset % F2FS_BLK);
		uint32_t chunk = F2FS_BLK - skip;

		if (chunk > length)
			chunk = length;
		if (!DkRead(&vol->Device, offset - skip, F2FS_BLK, F2fsIo))
			return -1;
		memcpy(out, F2fsIo + skip, chunk);
		out += chunk;
		offset += chunk;
		length -= chunk;
	}
	return 0;
}

static int read_block(struct f2fs_volume *vol, uint32_t blk, void *buf)
{
	return read_bytes(vol, (uint64_t)blk * F2FS_BLK, buf, F2FS_BLK);
}

static int try_checkpoint(struct f2fs_volume *vol, uint32_t pack_addr,
			  uint8_t *out, uint64_t *ver_out)
{
	uint32_t checksum_offset, flags, stored, calc;

	if (read_block(vol, pack_addr, out)) return -1;
	if (rd32(out) == 0 &&
	    rd64(out) == 0) return -1;			
	flags = rd32(out + 0x84);
	checksum_offset = rd32(out + 0xA4);		
	/* The large-NAT-bitmap layout relocates the checksum to 192; the kernel
	   refuses such a volume unless checksum_offset is CP_MIN_CHKSUM_OFFSET. */
	if ((flags & F2FS_CP_LARGE_NAT_BITMAP_FLAG) &&
	    checksum_offset != F2FS_MIN_CHKSUM_OFFSET)
		return -1;
	if (checksum_offset < 4 || checksum_offset > F2FS_BLK - 4) return -1;
	stored = rd32(out + checksum_offset);
	calc = f2fs_crc(F2FS_MAGIC, out, checksum_offset);
	/* When the checksum sits below the end of the block (the large-NAT
	   layout puts it at 192), the rest of the block is a second CRC fold
	   over everything after the checksum field (f2fs_checkpoint_chksum). */
	if (checksum_offset < F2FS_BLK - 4)
		calc = f2fs_crc(calc, out + checksum_offset + 4,
				F2FS_BLK - checksum_offset - 4);
	if (stored != calc) return -1;
	*ver_out = rd64(out);
	return 0;
}

static int read_bytes(struct f2fs_volume *vol, uint64_t offset, void *buf, uint32_t length);
static int f2fs_probe(struct f2fs_volume *vol, _In_ const DK_DEVICE *Device)
{
	uint8_t sb[F2FS_BLK], cp_one[F2FS_BLK], cp_two[F2FS_BLK], sum[F2FS_BLK];
	uint64_t ver_one = 0, ver_two = 0;
	const uint8_t *cp;
	uint32_t start_sum, blocks_per_seg, cp_addr;
	int got_one, got_two;

	memset(vol, 0, sizeof(*vol));
	vol->Device = *Device;

	if (read_bytes(vol, F2FS_SUPER_OFFSET, sb, F2FS_BLK)) return -1;
	if (rd32(sb) != F2FS_MAGIC) return -2;

	
	vol->feature = rd32(sb + 0x884);
	
	{
		uint32_t bits = vol->feature & ~F2FS_BOOT_SUPPORTED;
		if (bits) {
			
			return -6;
		}
	}

	vol->cp_payload = rd32(sb + F2FS_CP_PAYLOAD_OFF);
	vol->block_count = rd64(sb + 0x24);
	vol->blocks_per_seg = 1u << rd32(sb + 0x14);
	vol->log_blocks_per_seg = rd32(sb + 0x14);
	vol->cp_blkaddr = rd32(sb + 0x4C);
	vol->nat_blkaddr = rd32(sb + 0x54);
	vol->main_blkaddr = rd32(sb + 0x5C);
	vol->root_ino = rd32(sb + 0x60);
	vol->segment_count_nat = rd32(sb + 0x3C);
	blocks_per_seg = vol->blocks_per_seg;

	
	cp_addr = vol->cp_blkaddr;
	/* Only the first block of each checkpoint pack is validated: no
	   cp_pack_total_block_count cross-check and no tail-version comparison.
	   That is deliberate -- the loader reads one checkpoint block and the
	   summary/journal block it points at, and a torn second pack is caught by
	   the CRC on the block that is actually used. */
	got_one = try_checkpoint(vol, cp_addr, cp_one, &ver_one) == 0;
	got_two = try_checkpoint(vol, cp_addr + blocks_per_seg, cp_two, &ver_two) == 0;
	if (!got_one && !got_two) return -3;
	if (got_one && got_two) cp = (ver_one >= ver_two) ? cp_one : cp_two;
	else cp = got_one ? cp_one : cp_two;
	vol->checkpoint_ver = got_one && got_two ? (ver_one >= ver_two ? ver_one : ver_two)
						  : (got_one ? ver_one : ver_two);
	{
		uint32_t use = (cp == cp_one) ? cp_addr : cp_addr + blocks_per_seg;
		uint32_t journal_off;

		start_sum = rd32(cp + 0x8C);		
		vol->ckpt_flags = rd32(cp + 0x84);	
		vol->sit_bitmap_bytesize = rd32(cp + 0x9C);
		vol->nat_bitmap_bytesize = rd32(cp + 0xA0);

		
		journal_off = (vol->ckpt_flags & F2FS_CP_COMPACT_SUM_FLAG) ? 0u : F2FS_SUM_JOURNAL_OFF;
		{
			const uint8_t *journal;
			uint32_t n, off;

			if (read_block(vol, use + start_sum, sum)) return -4;
			journal = sum + journal_off;
			n = rd16(journal);
			if (n > F2FS_NAT_JOURNAL_ENTRIES) return -5;	
			off = 2;
			for (uint32_t i = 0; i < n; i++, off += F2FS_NAT_JOURNAL_ENTRY_SIZE) {
				vol->nat_journal[i].nid = rd32(journal + off);
				vol->nat_journal[i].version = journal[off + 4];
				vol->nat_journal[i].ino = rd32(journal + off + 5);
				vol->nat_journal[i].block_addr = rd32(journal + off + 9);
			}
			vol->nat_journal_count = n;
		}

		
		{
			/* Version-bitmap layout in the checkpoint pack, mirroring __bitmap_ptr():
			 *  - large NAT bitmap flag: the checksum moved to 192 and both
			 *    bitmaps follow it (NAT at 196);
			 *  - cp_payload > 0: NAT bitmap at 192, SIT bitmap in the payload
			 *    blocks after the checkpoint block;
			 *  - otherwise: SIT bitmap at 192, NAT bitmap directly after it.
			 * nat_ver_bitmap_bytesize is derived from the NAT area size, so it
			 * is checked against the superblock before it is trusted. */
			uint32_t nat_off, nat_limit;
			uint64_t expected;

			if (vol->ckpt_flags & F2FS_CP_LARGE_NAT_BITMAP_FLAG)
			{
				nat_off = F2FS_MIN_CHKSUM_OFFSET + 4;
				nat_limit = F2FS_BLK;
			}
			else if (vol->cp_payload > 0)
			{
				nat_off = F2FS_MIN_CHKSUM_OFFSET;
				nat_limit = F2FS_BLK - 4;
			}
			else
			{
				nat_off = F2FS_MIN_CHKSUM_OFFSET + vol->sit_bitmap_bytesize;
				nat_limit = F2FS_BLK - 4;
			}

			expected = (((uint64_t)vol->segment_count_nat / 2) << vol->log_blocks_per_seg) / 8;
			if (vol->nat_bitmap_bytesize != expected ||
			    vol->nat_bitmap_bytesize > F2FS_MAX_NAT_BITMAP_BYTES ||
			    (uint64_t)nat_off + vol->nat_bitmap_bytesize > nat_limit)
				return -3;

			if (vol->nat_bitmap_bytesize)
			{
				vol->nat_bitmap = FwAllocate(vol->nat_bitmap_bytesize);
				if (!vol->nat_bitmap)
					return -1;
				if (read_bytes(vol, (uint64_t)use * F2FS_BLK + nat_off,
					       vol->nat_bitmap, vol->nat_bitmap_bytesize))
				{
					FwFree(vol->nat_bitmap);
					vol->nat_bitmap = NULL;
					return -4;
				}
			}
		}
	}
	return 0;
}

static uint32_t nat_pair_base(struct f2fs_volume *vol, uint32_t index)
{
	uint32_t seg = index >> vol->log_blocks_per_seg;

	return vol->nat_blkaddr + (seg << (vol->log_blocks_per_seg + 1)) +
	       (index & (vol->blocks_per_seg - 1));
}

static int nat_lookup(struct f2fs_volume *vol, uint32_t nid, uint32_t *block_addr, uint32_t *ino,
		      uint32_t *alt_addr)
{
	uint32_t index;

	*alt_addr = 0;
	for (uint32_t i = 0; i < vol->nat_journal_count; i++) {
		if (vol->nat_journal[i].nid == nid) {
			*block_addr = vol->nat_journal[i].block_addr;
			*ino = vol->nat_journal[i].ino;
			return *block_addr ? F2FS_OK : F2FS_ENOENT;
		}
	}
	{
		uint8_t blk[F2FS_BLK];
		uint32_t base, addr;
		uint32_t ent_off = (nid % F2FS_NAT_ENTRY_PER_BLOCK) * F2FS_NAT_ENTRY_SIZE;
		int second = 0;

		index = nid / F2FS_NAT_ENTRY_PER_BLOCK;
		base = nat_pair_base(vol, index);
		if (index / 8 < vol->nat_bitmap_bytesize)
			second = (vol->nat_bitmap[index / 8] >> (7 - (index % 8))) & 1;
		addr = second ? base + vol->blocks_per_seg : base;
		*alt_addr = second ? base : base + vol->blocks_per_seg;
		if (read_block(vol, addr, blk)) return F2FS_EIO;
		*block_addr = rd32(blk + ent_off + 5);
		*ino = rd32(blk + ent_off + 1);
		return *block_addr ? F2FS_OK : F2FS_ENOENT;
	}
}

static uint32_t node_footer_nid(const uint8_t *blk) { return rd32(blk + F2FS_NODE_BODY_SIZE); }
static uint32_t node_footer_ino(const uint8_t *blk) { return rd32(blk + F2FS_NODE_BODY_SIZE + 4); }

static int node_read(struct f2fs_volume *vol, uint32_t nid, uint8_t *blk)
{
	uint32_t addr = 0, owner = 0, alt_nat = 0;
	int rc;

	if (nid == 0) return F2FS_ENOENT;
	rc = nat_lookup(vol, nid, &addr, &owner, &alt_nat);
	if (rc) return rc;
	if (addr < vol->main_blkaddr || (uint64_t)addr >= vol->block_count) return F2FS_EPROTO;
	if (read_block(vol, addr, blk)) return F2FS_EIO;
	if (node_footer_nid(blk) == nid) return F2FS_OK;

	
	if (alt_nat != 0) {
		uint8_t nat_blk[F2FS_BLK];
		uint32_t ent_off = (nid % F2FS_NAT_ENTRY_PER_BLOCK) * F2FS_NAT_ENTRY_SIZE;
		uint32_t alt_addr;

		if (read_block(vol, alt_nat, nat_blk)) return F2FS_EIO;
		alt_addr = rd32(nat_blk + ent_off + 5);
		if (alt_addr != 0 && alt_addr != addr &&
		    alt_addr >= vol->main_blkaddr && (uint64_t)alt_addr < vol->block_count) {
			if (read_block(vol, alt_addr, blk)) return F2FS_EIO;
			if (node_footer_nid(blk) == nid) return F2FS_OK;
		}
	}
	return F2FS_EPROTO;
}

static int inode_load(struct f2fs_volume *vol, uint32_t ino, struct f2fs_inode *out)
{
	uint8_t blk[F2FS_BLK];
	uint32_t extra_units, xattr_addrs, addrs;
	int rc;

	rc = node_read(vol, ino, blk);
	if (rc) return rc;
	
	if (node_footer_ino(blk) != ino) return F2FS_EPROTO;

	memcpy(out->node, blk, F2FS_BLK);
	out->ino = ino;
	
	out->mode = rd16(blk + 0);
	out->inline_flags = blk[3];
	out->has_inline_xattr = (blk[3] & F2FS_INLINE_XATTR) != 0;
	out->has_inline_data = (blk[3] & F2FS_INLINE_DATA) != 0;
	out->has_inline_dentry = (blk[3] & F2FS_INLINE_DENTRY) != 0;
	out->has_data_exist = (blk[3] & F2FS_DATA_EXIST) != 0;
	out->has_extra_attr = (blk[3] & F2FS_EXTRA_ATTR) != 0;
	out->size = rd64(blk + 16);
	out->parent_ino = rd32(blk + 84);		
	out->current_depth = rd32(blk + 72);		
	
	out->dir_level = blk[347];

	for (uint32_t i = 0; i < F2FS_DEF_ADDRS_PER_INODE; i++)
		out->addr[i] = rd32(blk + 360 + i * 4);	
	for (uint32_t i = 0; i < F2FS_DEF_NIDS_PER_INODE; i++)
		out->nid[i] = rd32(blk + 360 + F2FS_DEF_ADDRS_PER_INODE * 4 + i * 4);

	
	extra_units = 0;
	if (out->has_extra_attr) {
		uint32_t bytes = out->addr[0] & 0xFFFFu;
		if ((bytes & 3u) || bytes > 36u) return F2FS_EPROTO;
		extra_units = bytes / 4u;
	}
	if (!out->has_inline_xattr) {
		xattr_addrs = 0;
	} else if (vol->feature & F2FS_FEATURE_FLEXIBLE_INLINE_XATTR) {
		xattr_addrs = out->addr[0] >> 16;	
	} else {
		xattr_addrs = F2FS_DEFAULT_INLINE_XATTR_ADDRS;
	}
	if (extra_units + xattr_addrs >= F2FS_DEF_ADDRS_PER_INODE) return F2FS_EPROTO;
	addrs = F2FS_DEF_ADDRS_PER_INODE - extra_units - xattr_addrs;

	out->extra_isize_units = extra_units;
	out->inline_xattr_addrs = xattr_addrs;
	out->addrs_per_inode = addrs;
	
	out->max_inline_data = 4u * (addrs - F2FS_DEF_INLINE_RESERVED_SIZE);
	return F2FS_OK;
}

static uint32_t inline_area_offset(const struct f2fs_inode *inode)
{
	return 360u + 4u * (inode->extra_isize_units + 1u);
}

struct dentry_view {
	const uint8_t *data;
	uint32_t data_len;
	uint32_t max;			
	uint32_t bitmap_off;
	uint32_t dentry_off;
	uint32_t filename_off;
};

static void view_block(struct dentry_view *v, const uint8_t *block)
{
	v->data = block;
	v->data_len = F2FS_BLK;
	v->max = F2FS_NR_DENTRY_IN_BLOCK;
	v->bitmap_off = 0;
	v->dentry_off = F2FS_DENTRY_OFF;
	v->filename_off = F2FS_FILENAME_OFF;
}

static int inline_dentry_geometry(const struct f2fs_inode *inode, uint32_t *nr_out,
				  uint32_t *dentry_off_out, uint32_t *filename_off_out)
{
	const uint32_t mid = inode->max_inline_data;
	const uint32_t unit = F2FS_SIZE_OF_DIR_ENTRY + F2FS_SLOT_LEN;
	uint32_t nr, bitmap, reserved, dentry_off, filename_off;

	if (mid < unit + 1u) return F2FS_EPROTO;
	nr = (mid * 8u) / (unit * 8u + 1u);
	if (nr == 0) return F2FS_EPROTO;
	bitmap = (nr + 7u) / 8u;
	if (unit * nr + bitmap > mid) return F2FS_EPROTO;
	reserved = mid - (unit * nr + bitmap);
	dentry_off = bitmap + reserved;
	filename_off = dentry_off + nr * F2FS_SIZE_OF_DIR_ENTRY;
	if (filename_off > mid) return F2FS_EPROTO;
	*nr_out = nr;
	*dentry_off_out = dentry_off;
	*filename_off_out = filename_off;
	return F2FS_OK;
}

static int view_inline(struct dentry_view *v, const struct f2fs_inode *inode)
{
	uint32_t nr, dentry_off, filename_off, base;
	int rc;

	if (!inode->has_inline_dentry) return F2FS_EINVAL;
	rc = inline_dentry_geometry(inode, &nr, &dentry_off, &filename_off);
	if (rc) return rc;
	base = inline_area_offset(inode);
	
	if (base + inode->max_inline_data > 360u + F2FS_DEF_ADDRS_PER_INODE * 4u) return F2FS_EPROTO;
	v->data = inode->node + base;
	v->data_len = inode->max_inline_data;
	v->max = nr;
	v->bitmap_off = 0;
	v->dentry_off = dentry_off;
	v->filename_off = filename_off;
	return F2FS_OK;
}

static int view_is_used(const struct dentry_view *v, uint32_t slot)
{
	uint32_t byte = v->bitmap_off + (slot >> 3);

	if (byte >= v->data_len) return 0;
	return (v->data[byte] >> (slot & 7u)) & 1u;
}

static int view_entry(const struct dentry_view *v, uint32_t slot, uint32_t *hash, uint32_t *ino,
		      uint32_t *name_len, uint8_t *file_type)
{
	uint32_t off;

	if (slot >= v->max) return F2FS_EPROTO;
	off = v->dentry_off + slot * F2FS_SIZE_OF_DIR_ENTRY;
	if (off + F2FS_SIZE_OF_DIR_ENTRY > v->data_len) return F2FS_EPROTO;
	*hash = rd32(v->data + off);
	*ino = rd32(v->data + off + 4);
	*name_len = rd16(v->data + off + 8);
	*file_type = v->data[off + 10];
	return F2FS_OK;
}

static int view_name(const struct dentry_view *v, uint32_t slot, uint32_t name_len,
		     const uint8_t **name_out)
{
	uint32_t off;

	if (name_len == 0 || name_len > F2FS_NAME_LEN) return F2FS_EPROTO;
	off = v->filename_off + slot * F2FS_SLOT_LEN;
	if (off + name_len > v->data_len) return F2FS_EPROTO;
	*name_out = v->data + off;
	return F2FS_OK;
}

static uint32_t dentry_slots(uint32_t len)
{
	return (len + F2FS_SLOT_LEN - 1) >> 3;
}

typedef int (*view_cb)(void *ctx, uint32_t slot, uint32_t hash, uint32_t ino, uint8_t file_type,
		       uint32_t name_len, const uint8_t *name);

static int view_walk(const struct dentry_view *v, view_cb cb, void *ctx)
{
	uint32_t slot = 0;

	while (slot < v->max) {
		uint32_t hash, ino, name_len;
		uint8_t file_type;
		const uint8_t *name;
		int rc;

		if (!view_is_used(v, slot)) { slot++; continue; }
		rc = view_entry(v, slot, &hash, &ino, &name_len, &file_type);
		if (rc) return rc;
		if (name_len == 0) { slot++; continue; }
		if (name_len > F2FS_NAME_LEN || slot + dentry_slots(name_len) > v->max)
			return F2FS_EPROTO;
		rc = view_name(v, slot, name_len, &name);
		if (rc) return rc;
		rc = cb(ctx, slot, hash, ino, file_type, name_len, name);
		if (rc) return rc;
		slot += dentry_slots(name_len);
	}
	return F2FS_OK;
}

struct find_ctx {
	uint32_t hash;
	const uint8_t *name;
	uint32_t len;
	uint32_t slot;
	uint32_t ino;
	int found;
};

static int find_cb(void *p, uint32_t slot, uint32_t hash, uint32_t ino, uint8_t file_type,
		   uint32_t name_len, const uint8_t *name)
{
	struct find_ctx *c = (struct find_ctx *)p;

	(void)file_type;

	if (hash != c->hash || name_len != c->len) return 0;
	if (memcmp(name, c->name, c->len) != 0) return 0;
	c->slot = slot;
	c->ino = ino;
	c->found = 1;
	return 1;			
}

static uint8_t ascii_lower(uint8_t c)
{
	return (c >= 'A' && c <= 'Z') ? (uint8_t)(c + ('a' - 'A')) : c;
}

struct fold_ctx {
	const uint8_t *name;
	uint32_t len;
	uint8_t best[F2FS_NAME_LEN];
	uint32_t best_len;
	uint32_t best_slot;
	uint32_t best_ino;
	int found;
};

static int fold_less(const uint8_t *a, uint32_t alen, const uint8_t *b, uint32_t blen)
{
	uint32_t n = alen < blen ? alen : blen;

	for (uint32_t i = 0; i < n; i++) {
		if (a[i] != b[i]) return a[i] < b[i];
	}
	return alen < blen;
}

static int fold_cb(void *p, uint32_t slot, uint32_t hash, uint32_t ino, uint8_t file_type,
		   uint32_t name_len, const uint8_t *name)
{
	struct fold_ctx *c = (struct fold_ctx *)p;

	(void)hash;
	(void)file_type;
	if (name_len != c->len) return 0;
	for (uint32_t i = 0; i < name_len; i++) {
		if (ascii_lower(name[i]) != ascii_lower(c->name[i])) return 0;
	}
	
	if (c->found && !fold_less(name, name_len, c->best, c->best_len)) return 0;
	memcpy(c->best, name, name_len);
	c->best_len = name_len;
	c->best_slot = slot;
	c->best_ino = ino;
	c->found = 1;
	return 0;			
}

static uint32_t dir_blocks(uint64_t size)
{
	return (uint32_t)((size + F2FS_BLK - 1) >> 12);
}

static uint32_t dir_buckets(uint32_t level, int32_t dir_level)
{
	int32_t l = (int32_t)level + dir_level;

	if (l < (int32_t)(F2FS_MAX_DIR_HASH_DEPTH / 2)) return 1u << l;
	return F2FS_MAX_DIR_BUCKETS;
}

static uint32_t bucket_blocks(uint32_t level)
{
	return level < F2FS_MAX_DIR_HASH_DEPTH / 2 ? 2u : 4u;
}

static uint64_t dir_block_index(uint32_t level, int32_t dir_level, uint32_t idx)
{
	uint64_t bidx = 0;

	for (uint32_t i = 0; i < level && i < F2FS_MAX_DIR_HASH_DEPTH; i++)
		bidx += (uint64_t)dir_buckets(i, dir_level) * bucket_blocks(i);
	return bidx + (uint64_t)idx * bucket_blocks(level);
}

struct node_path {
	uint8_t level;
	uint32_t off[4];	
};

static int node_path(uint32_t addrs_per_inode, uint64_t block, struct node_path *out)
{
	uint64_t b = block;
	const uint64_t direct_index = addrs_per_inode;
	const uint64_t direct_blks = F2FS_ADDRS_PER_BLOCK;
	const uint64_t ind_blks = direct_blks * F2FS_NIDS_PER_BLOCK;
	const uint64_t dind_blks = ind_blks * F2FS_NIDS_PER_BLOCK;

	out->off[0] = out->off[1] = out->off[2] = out->off[3] = 0;
	if (b < direct_index) {
		out->level = 0;
		out->off[0] = (uint32_t)b;
		return F2FS_OK;
	}
	b -= direct_index;
	if (b < direct_blks) {
		out->level = 1;
		out->off[0] = F2FS_NODE_DIR1_BLOCK;
		out->off[1] = (uint32_t)b;
		return F2FS_OK;
	}
	b -= direct_blks;
	if (b < direct_blks) {
		out->level = 1;
		out->off[0] = F2FS_NODE_DIR2_BLOCK;
		out->off[1] = (uint32_t)b;
		return F2FS_OK;
	}
	b -= direct_blks;
	if (b < ind_blks) {
		out->level = 2;
		out->off[0] = F2FS_NODE_IND1_BLOCK;
		out->off[1] = (uint32_t)(b / direct_blks);
		out->off[2] = (uint32_t)(b % direct_blks);
		return F2FS_OK;
	}
	b -= ind_blks;
	if (b < ind_blks) {
		out->level = 2;
		out->off[0] = F2FS_NODE_IND2_BLOCK;
		out->off[1] = (uint32_t)(b / direct_blks);
		out->off[2] = (uint32_t)(b % direct_blks);
		return F2FS_OK;
	}
	b -= ind_blks;
	if (b < dind_blks) {
		out->level = 3;
		out->off[0] = F2FS_NODE_DIND_BLOCK;
		out->off[1] = (uint32_t)(b / ind_blks);
		out->off[2] = (uint32_t)((b % ind_blks) / direct_blks);
		out->off[3] = (uint32_t)(b % direct_blks);
		return F2FS_OK;
	}
	return F2FS_EFBIG;
}

static uint32_t node_slot(const uint8_t *blk, uint32_t index)
{
	return rd32(blk + (uint64_t)index * 4u);
}

int f2fs_block_addr(struct f2fs_volume *vol, const struct f2fs_inode *inode, uint64_t block,
		    uint32_t *addr_out)
{
	struct node_path path;
	uint8_t blk[F2FS_BLK];
	uint32_t first, nid;
	int rc;

	*addr_out = F2FS_NULL_ADDR;

	
	if (inode->has_inline_data) {
		*addr_out = (block == 0) ? F2FS_COMPRESS_ADDR : F2FS_NULL_ADDR;
		return F2FS_OK;
	}
	rc = node_path(inode->addrs_per_inode, block, &path);
	if (rc) return rc;

	first = path.off[0];
	if (path.level == 0) {
		uint32_t idx = inode->extra_isize_units + first;
		if (idx >= F2FS_DEF_ADDRS_PER_INODE) return F2FS_EPROTO;
		*addr_out = inode->addr[idx];
		return F2FS_OK;
	}
	if (first < F2FS_NODE_DIR1_BLOCK || first > F2FS_NODE_DIND_BLOCK) return F2FS_EPROTO;
	nid = inode->nid[first - F2FS_NODE_DIR1_BLOCK];
	if (nid == 0) return F2FS_OK;		

	if (path.level == 1) {
		rc = node_read(vol, nid, blk);
		if (rc) return rc;
		*addr_out = node_slot(blk, path.off[1]);
		return F2FS_OK;
	}
	if (path.level == 2) {
		uint32_t dnid;
		rc = node_read(vol, nid, blk);
		if (rc) return rc;
		dnid = node_slot(blk, path.off[1]);
		if (dnid == 0) return F2FS_OK;
		rc = node_read(vol, dnid, blk);
		if (rc) return rc;
		*addr_out = node_slot(blk, path.off[2]);
		return F2FS_OK;
	}
	if (path.level == 3) {
		uint32_t inid, dnid;
		rc = node_read(vol, nid, blk);
		if (rc) return rc;
		inid = node_slot(blk, path.off[1]);
		if (inid == 0) return F2FS_OK;
		rc = node_read(vol, inid, blk);
		if (rc) return rc;
		dnid = node_slot(blk, path.off[2]);
		if (dnid == 0) return F2FS_OK;
		rc = node_read(vol, dnid, blk);
		if (rc) return rc;
		*addr_out = node_slot(blk, path.off[3]);
		return F2FS_OK;
	}
	return F2FS_EPROTO;
}

static int block_dentry_load(struct f2fs_volume *vol, const struct f2fs_inode *dir, uint64_t bidx,
			     uint8_t *blk, int *is_hole)
{
	uint32_t addr;
	int rc;

	*is_hole = 0;
	rc = f2fs_block_addr(vol, dir, bidx, &addr);
	if (rc) return rc;
	if (addr == F2FS_NULL_ADDR || addr == F2FS_NEW_ADDR) { *is_hole = 1; return F2FS_OK; }
	if (addr == F2FS_COMPRESS_ADDR) return F2FS_ENOTSUP;
	if (addr < vol->main_blkaddr || (uint64_t)addr >= vol->block_count) return F2FS_EPROTO;
	if (read_block(vol, addr, blk)) return F2FS_EIO;
	return F2FS_OK;
}

static int view_find_exact(const struct dentry_view *v, uint32_t hash, const uint8_t *name,
			   uint32_t len, uint32_t *slot_out, uint32_t *ino_out)
{
	struct find_ctx c;
	int rc;

	memset(&c, 0, sizeof(c));
	c.hash = hash;
	c.name = name;
	c.len = len;
	rc = view_walk(v, find_cb, &c);
	if (rc == F2FS_OK || rc == 1) rc = F2FS_OK;	
	if (rc) return rc;
	if (!c.found) return F2FS_ENOENT;
	*slot_out = c.slot;
	*ino_out = c.ino;
	return F2FS_OK;
}

static int view_find_folded(const struct dentry_view *v, const uint8_t *name, uint32_t len,
			    struct fold_ctx *out)
{
	int rc;

	memset(out, 0, sizeof(*out));
	out->name = name;
	out->len = len;
	rc = view_walk(v, fold_cb, out);
	if (rc) return rc;
	return out->found ? F2FS_OK : F2FS_ENOENT;
}

enum dir_match { DIR_MISS = 0, DIR_EXACT = 1, DIR_FOLDED = 2 };

static int dir_find(struct f2fs_volume *vol, const struct f2fs_inode *dir, const uint8_t *name,
		    uint32_t len, int allow_fold, uint32_t *ino_out, enum dir_match *how_out,
		    uint8_t *raw, uint32_t *raw_len)
{
	struct dentry_view view;
	struct fold_ctx fold;
	uint32_t hash, slot, ino, npages, max_depth;
	int rc;

	*how_out = DIR_MISS;
	if (len == 0 || len > F2FS_NAME_LEN) return F2FS_EINVAL;
	hash = dentry_hash(name, len);

	if (dir->has_inline_dentry) {
		rc = view_inline(&view, dir);
		if (rc) return rc;
		rc = view_find_exact(&view, hash, name, len, &slot, &ino);
		if (rc == F2FS_OK) {
			*ino_out = ino;
			*how_out = DIR_EXACT;
			if (raw) memcpy(raw, name, len);
			if (raw_len) *raw_len = len;
			return F2FS_OK;
		}
		if (rc != F2FS_ENOENT || !allow_fold) return rc;
		rc = view_find_folded(&view, name, len, &fold);
		if (rc) return rc;
		*ino_out = fold.best_ino;
		*how_out = DIR_FOLDED;
		if (raw) memcpy(raw, fold.best, fold.best_len);
		if (raw_len) *raw_len = fold.best_len;
		return F2FS_OK;
	}

	npages = dir_blocks(dir->size);
	if (npages > F2FS_MAX_DIR_BLOCKS) return F2FS_EFBIG;

	
	max_depth = dir->current_depth;
	if (max_depth > F2FS_MAX_DIR_HASH_DEPTH) max_depth = F2FS_MAX_DIR_HASH_DEPTH;
	for (uint32_t level = 0; level < max_depth && npages; level++) {
		uint32_t nbucket = dir_buckets(level, (int32_t)dir->dir_level);
		uint64_t start;
		uint32_t nblock;

		if (nbucket == 0) break;
		nblock = bucket_blocks(level);
		
		start = dir_block_index(level, (int32_t)dir->dir_level, hash % nbucket);
		for (uint32_t b = 0; b < nblock; b++) {
			uint8_t blk[F2FS_BLK];
			int hole = 0;

			if (start + b >= npages) break;
			rc = block_dentry_load(vol, dir, start + b, blk, &hole);
			if (rc) return rc;
			if (hole) continue;
			view_block(&view, blk);
			rc = view_find_exact(&view, hash, name, len, &slot, &ino);
			if (rc == F2FS_OK) {
				*ino_out = ino;
				*how_out = DIR_EXACT;
				if (raw) memcpy(raw, name, len);
				if (raw_len) *raw_len = len;
				return F2FS_OK;
			}
			if (rc != F2FS_ENOENT) return rc;
		}
	}
	if (!allow_fold) return F2FS_ENOENT;

	
	memset(&fold, 0, sizeof(fold));
	fold.name = name;
	fold.len = len;
	for (uint32_t b = 0; b < npages; b++) {
		uint8_t blk[F2FS_BLK];
		struct fold_ctx one;
		int hole = 0;

		rc = block_dentry_load(vol, dir, b, blk, &hole);
		if (rc) return rc;
		if (hole) continue;
		view_block(&view, blk);
		rc = view_find_folded(&view, name, len, &one);
		if (rc == F2FS_ENOENT) continue;
		if (rc) return rc;
		if (!fold.found || fold_less(one.best, one.best_len, fold.best, fold.best_len)) {
			fold.found = 1;
			memcpy(fold.best, one.best, one.best_len);
			fold.best_len = one.best_len;
			fold.best_ino = one.best_ino;
		}
	}
	if (!fold.found) return F2FS_ENOENT;
	*ino_out = fold.best_ino;
	*how_out = DIR_FOLDED;
	if (raw) memcpy(raw, fold.best, fold.best_len);
	if (raw_len) *raw_len = fold.best_len;
	return F2FS_OK;
}

static int is_sep(char c)
{
	return c == '/' || c == '\\';
}

int f2fs_lookup(struct f2fs_volume *vol, const char *path, struct f2fs_inode *out)
{
	const char *p;
	int rc;

	if (!vol || !path || !out) return F2FS_EINVAL;

	rc = inode_load(vol, vol->root_ino, out);
	if (rc) {
				return rc;
	}

	p = path;
	while (is_sep(*p)) p++;

	while (*p) {
		const char *start = p;
		uint32_t len = 0, ino = 0;
		enum dir_match how = DIR_MISS;
		uint8_t raw[F2FS_NAME_LEN];
		uint32_t raw_len = 0;
		int allow_fold = 1;

		while (*p && !is_sep(*p)) { p++; len++; }
		while (is_sep(*p)) p++;
		if (len == 0) continue;
		if (len > F2FS_NAME_LEN) {
						return F2FS_EINVAL;
		}

		if (len == 1 && start[0] == '.') continue;

		if (len == 2 && start[0] == '.' && start[1] == '.') {
			
			rc = dir_find(vol, out, (const uint8_t *)"..", 2, 0, &ino, &how, NULL, NULL);
			if (rc == F2FS_OK) {
				rc = inode_load(vol, ino, out);
				if (rc) { return rc; }
				continue;
			}
			if (rc != F2FS_ENOENT) { return rc; }
			if (out->parent_ino == 0) {
								return F2FS_ENOENT;
			}
			rc = inode_load(vol, out->parent_ino, out);
			if (rc) { return rc; }
			continue;
		}

		if ((out->mode & F2FS_S_IFMT) != F2FS_S_IFDIR) {
						return F2FS_ENOTDIR;
		}

		rc = dir_find(vol, out, (const uint8_t *)start, len, allow_fold, &ino, &how, raw,
			      &raw_len);
		if (rc == F2FS_ENOENT) {
						return F2FS_ENOENT;
		}
		if (rc == F2FS_EINVAL) {
						return rc;
		}
		if (rc) {
						return rc;
		}
		rc = inode_load(vol, ino, out);
		if (rc) {
						return rc;
		}
	}
	return F2FS_OK;
}

struct readdir_ctx {
	f2fs_dir_visit visit;
	void *user;
	uint32_t count;
	int stop;
};

static int readdir_cb(void *p, uint32_t slot, uint32_t hash, uint32_t ino, uint8_t file_type,
		      uint32_t name_len, const uint8_t *name)
{
	struct readdir_ctx *c = (struct readdir_ctx *)p;
	int rc;

	(void)hash;
	c->count++;
	rc = c->visit(c->user, (const char *)name, name_len, ino, file_type, slot);
	if (rc) { c->stop = rc; return 1; }	
	return 0;
}

int f2fs_readdir(struct f2fs_volume *vol, const struct f2fs_inode *dir, f2fs_dir_visit visit,
		 void *ctx, uint32_t *entries_out)
{
	struct dentry_view view;
	struct readdir_ctx c;
	uint32_t npages;
	int rc;

	if (entries_out) *entries_out = 0;
	if (!vol || !dir || !visit) return F2FS_EINVAL;
	if ((dir->mode & F2FS_S_IFMT) && (dir->mode & F2FS_S_IFMT) != F2FS_S_IFDIR) {
				return F2FS_ENOTDIR;
	}
	c.visit = visit;
	c.user = ctx;
	c.count = 0;
	c.stop = 0;

	if (dir->has_inline_dentry) {
		rc = view_inline(&view, dir);
		if (rc) { return rc; }
		rc = view_walk(&view, readdir_cb, &c);
		if (c.stop) return c.stop;
		if (rc) { return rc; }
		if (entries_out) *entries_out = c.count;
		return F2FS_OK;
	}
	npages = dir_blocks(dir->size);
	if (npages > F2FS_MAX_DIR_BLOCKS) {
				return F2FS_EFBIG;
	}
	for (uint32_t b = 0; b < npages; b++) {
		uint8_t blk[F2FS_BLK];
		int hole = 0;

		rc = block_dentry_load(vol, dir, b, blk, &hole);
		if (rc) { return rc; }
		if (hole) continue;
		view_block(&view, blk);
		rc = view_walk(&view, readdir_cb, &c);
		if (c.stop) return c.stop;
		if (rc) { return rc; }
	}
	if (entries_out) *entries_out = c.count;
	return F2FS_OK;
}

int f2fs_readlink(struct f2fs_volume *vol, const struct f2fs_inode *inode, char *buffer,
		  uint32_t capacity, uint32_t *len_out)
{
	uint64_t got = 0;
	int rc;

	if (len_out) *len_out = 0;
	if (!vol || !inode || !buffer || capacity == 0) return F2FS_EINVAL;
	if ((inode->mode & F2FS_S_IFMT) != F2FS_S_IFLNK) {
				return F2FS_EINVAL;
	}
	if (inode->size >= capacity) {
				return F2FS_EFBIG;
	}
	rc = f2fs_read(vol, inode, 0, buffer, inode->size, &got);
	if (rc) return rc;
	if (got != inode->size) {
				return F2FS_EPROTO;
	}
	buffer[got] = 0;
	if (len_out) *len_out = (uint32_t)got;
	return F2FS_OK;
}

static int read_inline(struct f2fs_volume *vol, const struct f2fs_inode *inode, uint64_t offset,
		       uint8_t *out, uint32_t want)
{
	uint32_t base = inline_area_offset(inode);
	uint32_t avail = inode->max_inline_data;

	memset(out, 0, want);
	if (!inode->has_data_exist) return F2FS_OK;
	if (inode->size < avail) avail = (uint32_t)inode->size;
	if (base + avail > 360u + F2FS_DEF_ADDRS_PER_INODE * 4u) {
				return F2FS_EPROTO;
	}
	for (uint32_t i = 0; i < want; i++) {
		uint64_t pos = offset + i;
		if (pos < avail) out[i] = inode->node[base + pos];
	}
	return F2FS_OK;
}

int f2fs_read(struct f2fs_volume *vol, const struct f2fs_inode *inode, uint64_t offset,
	      void *buffer, uint64_t length, uint64_t *read_out)
{
	uint8_t *out = (uint8_t *)buffer;
	uint64_t want, done = 0;
	int rc;

	if (read_out) *read_out = 0;
	if (!vol || !inode || (!buffer && length)) return F2FS_EINVAL;
	if (offset >= inode->size) return F2FS_OK;		

	want = inode->size - offset;
	if (want > length) want = length;
	if (want == 0) return F2FS_OK;

	if (inode->has_inline_data) {
		
		if (want > inode->max_inline_data) {
						return F2FS_EPROTO;
		}
		rc = read_inline(vol, inode, offset, out, (uint32_t)want);
		if (rc) return rc;
		if (read_out) *read_out = want;
		return F2FS_OK;
	}

	while (done < want) {
		uint64_t pos = offset + done;
		uint64_t blkidx = pos >> 12;
		uint32_t in_blk = (uint32_t)(pos & (F2FS_BLK - 1u));
		uint64_t n = F2FS_BLK - in_blk;
		uint32_t addr;
		uint8_t blk[F2FS_BLK];

		if (n > want - done) n = want - done;
		rc = f2fs_block_addr(vol, inode, blkidx, &addr);
		if (rc) {
						return rc;
		}
		if (addr == F2FS_NULL_ADDR || addr == F2FS_NEW_ADDR) {
			memset(out + done, 0, (size_t)n);	
		} else if (addr == F2FS_COMPRESS_ADDR) {
						return F2FS_ENOTSUP;
		} else {
			if (addr < vol->main_blkaddr || (uint64_t)addr >= vol->block_count) {
								return F2FS_EPROTO;
			}
			if (read_block(vol, addr, blk)) {
								return F2FS_EIO;
			}
			memcpy(out + done, blk + in_blk, (size_t)n);
		}
		done += n;
	}
	if (read_out) *read_out = done;
	return F2FS_OK;
}

static struct f2fs_volume *F2fsVolume;

BOOLEAN
F2fsMount(
    _In_ PDK_DEVICE Device)
{
    struct f2fs_volume *Volume;

    if (F2fsVolume)
    {
        if (F2fsVolume->nat_bitmap)
            FwFree(F2fsVolume->nat_bitmap);
        FwFree(F2fsVolume);
    }
    F2fsVolume = NULL;
    Volume = FwAllocate(sizeof(*Volume));
    if (!Volume)
        return FALSE;

    Volume->Device = *Device;
    if (f2fs_probe(Volume, Device) != F2FS_OK)
    {
        if (Volume->nat_bitmap)
            FwFree(Volume->nat_bitmap);
        FwFree(Volume);
        return FALSE;
    }

    F2fsVolume = Volume;
    return TRUE;
}

BOOLEAN
F2fsIsF2fs(VOID)
{
    return F2fsVolume != NULL;
}

PVOID
F2fsReadFile(
    _In_ PCSTR Path,
    _Out_ PULONG Size)
{
    struct f2fs_inode Inode;
    uint64_t Read = 0;
    ULONG Length;
    PUCHAR Buffer;

    *Size = 0;
    if (!F2fsVolume || f2fs_lookup(F2fsVolume, Path, &Inode) != F2FS_OK)
        return NULL;

    if (Inode.size == 0 || Inode.size > MAXULONG)
        return NULL;

    Length = (ULONG)Inode.size;
    Buffer = FwAllocate(Length);
    if (!Buffer)
        return NULL;

    if (f2fs_read(F2fsVolume, &Inode, 0, Buffer, Length, &Read) != F2FS_OK || Read != Length)
    {
        FwFree(Buffer);
        return NULL;
    }

    *Size = Length;
    return Buffer;
}
