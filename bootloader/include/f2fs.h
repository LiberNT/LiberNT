/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     F2FS file system support
 * COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
 */

#pragma once

#include <bl.h>

BOOLEAN
F2fsMount(
    _In_ PDK_DEVICE Device);

BOOLEAN
F2fsIsF2fs(VOID);

PVOID
F2fsReadFile(
    _In_ PCSTR Path,
    _Out_ PULONG Size);

#define F2FS_BLK			4096u
#define F2FS_SUPER_OFFSET		1024u
#define F2FS_MAGIC			0xF2F52010u
#define F2FS_MAX_ACTIVE_LOGS		16
#define F2FS_NAT_ENTRY_SIZE		9u
#define F2FS_NAT_ENTRY_PER_BLOCK	(F2FS_BLK / F2FS_NAT_ENTRY_SIZE)

#define F2FS_SUM_JOURNAL_OFF		3584u
#define F2FS_SUM_JOURNAL_SIZE		507u

#define F2FS_NAT_JOURNAL_ENTRY_SIZE	13u
#define F2FS_NAT_JOURNAL_ENTRIES	((F2FS_SUM_JOURNAL_SIZE - 2u) / F2FS_NAT_JOURNAL_ENTRY_SIZE)
#define F2FS_DEF_ADDRS_PER_INODE	923u
#define F2FS_DEF_NIDS_PER_INODE		5u
#define F2FS_ADDRS_PER_BLOCK		1018u
#define F2FS_NIDS_PER_BLOCK		1018u
#define F2FS_NODE_FOOTER_SIZE		24u
#define F2FS_NODE_BODY_SIZE		(F2FS_BLK - F2FS_NODE_FOOTER_SIZE)
#define F2FS_NAME_LEN			255u
#define F2FS_MAX_PATH			260u
#define F2FS_MAX_NODE_CACHE		8

#define F2FS_FEATURE_EXTRA_ATTR		0x00000008u
#define F2FS_FEATURE_PRJQUOTA		0x00000010u
#define F2FS_FEATURE_INODE_CHKSUM	0x00000020u
#define F2FS_FEATURE_QUOTA_INO		0x00000080u
#define F2FS_FEATURE_INODE_CRTIME	0x00000100u
#define F2FS_FEATURE_LOST_FOUND		0x00000200u
#define F2FS_FEATURE_SB_CHKSUM		0x00000800u
#define F2FS_BOOT_SUPPORTED		(F2FS_FEATURE_EXTRA_ATTR | F2FS_FEATURE_PRJQUOTA | \
					 F2FS_FEATURE_INODE_CHKSUM | F2FS_FEATURE_FLEXIBLE_INLINE_XATTR | \
					 F2FS_FEATURE_QUOTA_INO | F2FS_FEATURE_INODE_CRTIME | \
					 F2FS_FEATURE_LOST_FOUND | F2FS_FEATURE_SB_CHKSUM)
#define F2FS_MAX_SYMLINK		4096u

#define F2FS_SIZE_OF_DIR_ENTRY		11u
#define F2FS_SLOT_LEN			8u
#define F2FS_NR_DENTRY_IN_BLOCK		214u
#define F2FS_DENTRY_BITMAP_SIZE		27u
#define F2FS_DENTRY_RESERVED_SIZE	3u
#define F2FS_DENTRY_OFF			30u
#define F2FS_FILENAME_OFF		2384u
#define F2FS_DEF_INLINE_RESERVED_SIZE	1u
#define F2FS_DEFAULT_INLINE_XATTR_ADDRS	50u
#define F2FS_MAX_DIR_HASH_DEPTH		63u
#define F2FS_MAX_DIR_BUCKETS		(1u << ((F2FS_MAX_DIR_HASH_DEPTH / 2) - 1))

#define F2FS_MAX_DIR_BLOCKS		65536u

#define F2FS_NULL_ADDR			0u
#define F2FS_NEW_ADDR			0xFFFFFFFFu
#define F2FS_COMPRESS_ADDR		0xFFFFFFFEu

#define F2FS_NODE_DIR1_BLOCK		(F2FS_DEF_ADDRS_PER_INODE + 1u)
#define F2FS_NODE_DIR2_BLOCK		(F2FS_DEF_ADDRS_PER_INODE + 2u)
#define F2FS_NODE_IND1_BLOCK		(F2FS_DEF_ADDRS_PER_INODE + 3u)
#define F2FS_NODE_IND2_BLOCK		(F2FS_DEF_ADDRS_PER_INODE + 4u)
#define F2FS_NODE_DIND_BLOCK		(F2FS_DEF_ADDRS_PER_INODE + 5u)

#define F2FS_INLINE_XATTR		0x01u
#define F2FS_INLINE_DATA		0x02u
#define F2FS_INLINE_DENTRY		0x04u
#define F2FS_DATA_EXIST			0x08u
#define F2FS_EXTRA_ATTR			0x20u

#define F2FS_FEATURE_FLEXIBLE_INLINE_XATTR 0x00000040u

#define F2FS_CP_COMPACT_SUM_FLAG	0x00000004u
#define F2FS_CP_LARGE_NAT_BITMAP_FLAG	0x00000400u

#define F2FS_MIN_CHKSUM_OFFSET		192u
#define F2FS_CP_PAYLOAD_OFF		1664u
/* The NAT version bitmap is one bit per NAT block; this bounds the copy the
   probe will allocate (1 MiB covers volumes well beyond any boot device). */
#define F2FS_MAX_NAT_BITMAP_BYTES	(1024u * 1024u)

#define F2FS_FT_UNKNOWN			0u
#define F2FS_FT_REG_FILE		1u
#define F2FS_FT_DIR			2u
#define F2FS_FT_CHRDEV			3u
#define F2FS_FT_BLKDEV			4u
#define F2FS_FT_FIFO			5u
#define F2FS_FT_SOCK			6u
#define F2FS_FT_SYMLINK			7u

#define F2FS_S_IFMT			0xF000u
#define F2FS_S_IFIFO			0x1000u
#define F2FS_S_IFCHR			0x2000u
#define F2FS_S_IFDIR			0x4000u
#define F2FS_S_IFBLK			0x6000u
#define F2FS_S_IFREG			0x8000u
#define F2FS_S_IFLNK			0xA000u
#define F2FS_S_IFSOCK			0xC000u

#define F2FS_OK				0
#define F2FS_EIO			(-1)	
#define F2FS_ENOENT			(-2)	
#define F2FS_EPROTO			(-3)	
#define F2FS_ENOTDIR			(-4)	
#define F2FS_ENOTSUP			(-5)	
#define F2FS_EINVAL			(-6)	
#define F2FS_EFBIG			(-7)	

struct f2fs_volume {
	DK_DEVICE Device;
	uint32_t log_blocks_per_seg;
	uint32_t blocks_per_seg;
	uint32_t cp_blkaddr;
	uint32_t nat_blkaddr;
	uint32_t main_blkaddr;
	uint32_t root_ino;
	uint32_t segment_count_nat;
	uint32_t sit_bitmap_bytesize;
	uint32_t nat_bitmap_bytesize;
	uint32_t cp_payload;
	uint64_t block_count;
	uint64_t checkpoint_ver;
	uint32_t ckpt_flags;		

	
	uint32_t feature;

	
	/* nat_bitmap_bytesize bytes, allocated by f2fs_probe; NULL when the
	   volume has no NAT blocks.  Sized from the checkpoint, not a fixed
	   buffer: real volumes need hundreds of bytes to several KiB. */
	uint8_t *nat_bitmap;

	
	struct {
		uint32_t nid;
		uint8_t version;
		uint32_t ino;
		uint32_t block_addr;
	} nat_journal[F2FS_NAT_JOURNAL_ENTRIES];
	uint32_t nat_journal_count;

	

	
	uint32_t fold_hits;
};

typedef int (*f2fs_dir_visit)(void *ctx, const char *name, uint32_t name_len, uint32_t ino,
			      uint8_t file_type, uint32_t slot);

struct f2fs_inode {
	uint32_t ino;
	uint64_t size;
	uint32_t mode;

	
	uint8_t inline_flags;
	uint8_t has_inline_data;	
	uint8_t has_inline_dentry;	
	uint8_t has_inline_xattr;
	uint8_t has_extra_attr;
	uint8_t has_data_exist;		

	
	uint32_t extra_isize_units;	
	uint32_t inline_xattr_addrs;	
	uint32_t addrs_per_inode;	
	uint32_t max_inline_data;	

	uint32_t parent_ino;		
	uint32_t current_depth;		
	uint8_t dir_level;		

	uint8_t node[F2FS_BLK];		
	uint32_t addr[F2FS_DEF_ADDRS_PER_INODE];
	uint32_t nid[F2FS_DEF_NIDS_PER_INODE];
};
