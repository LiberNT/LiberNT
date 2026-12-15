/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A name lookup in a directory block stays inside the block
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <ext4_config.h>
#include <ext4_types.h>
#include <ext4_errno.h>
#include <ext4_super.h>
#include <ext4_dir.h>

#define BLOCK_SIZE 1024

void ext4_port_dbg(const char *fmt, ...)
{
	(void)fmt;
}

void ext4_port_assert_fail(const char *file, int line)
{
	fprintf(stderr, "lwext4 assertion at %s:%d\n", file, line);
	abort();
}

static struct ext4_sblock Sb;
static uint8_t *Block;

/* The block ends where an inaccessible page starts */
static void MapBlock(void)
{
	long Page = sysconf(_SC_PAGESIZE);
	uint8_t *Map = mmap(NULL, 2 * Page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);

	if (Map == MAP_FAILED || mprotect(Map + Page, Page, PROT_NONE)) {
		printf("cannot map the block\n");
		exit(2);
	}
	Block = Map + Page - BLOCK_SIZE;
	memset(Block, 0, BLOCK_SIZE);
	Sb.rev_level = to_le32(1);
	Sb.log_block_size = 0;
}

static void PutEntry(uint32_t Offset, uint32_t Inode, uint16_t Length, uint8_t NameLength, const char *Name)
{
	struct ext4_dir_en *En = (struct ext4_dir_en *)(Block + Offset);

	En->inode = to_le32(Inode);
	En->entry_len = to_le16(Length);
	En->name_len = NameLength;
	if (Name)
		memcpy(Block + Offset + 8, Name, strlen(Name));
}

/* Exit 0 for EOK at Expected, 1 for EOK elsewhere, 3 for ENOENT, 4 for another error */
static int Find(const char *Name, uint32_t Expected)
{
	struct ext4_block B = { 0 };
	struct ext4_dir_en *Found = NULL;
	int Rc;

	B.data = Block;
	Rc = ext4_dir_find_in_block(&B, &Sb, strlen(Name), Name, &Found);
	if (Rc == EOK)
		return (uint8_t *)Found == Block + Expected ? 0 : 1;
	return Rc == ENOENT ? 3 : 4;
}

static int Failures;

static void Expect(const char *What, void (*Build)(void), const char *Name, uint32_t Expected, int ExpectedExit)
{
	pid_t Child = fork();
	int Status;

	if (Child == 0) {
		MapBlock();
		Build();
		_exit(Find(Name, Expected));
	}
	if (Child < 0 || waitpid(Child, &Status, 0) != Child) {
		printf("a case could not run\n");
		exit(2);
	}
	if (WIFSIGNALED(Status)) {
		printf("FAIL %s: read past the block (signal %d)\n", What, WTERMSIG(Status));
		Failures++;
	} else if (WEXITSTATUS(Status) != ExpectedExit) {
		printf("FAIL %s: exit %d, expected %d\n", What, WEXITSTATUS(Status), ExpectedExit);
		Failures++;
	}
}

static void Normal(void)
{
	PutEntry(0, 2, 12, 1, ".");
	PutEntry(12, 2, 12, 2, "..");
	PutEntry(24, 12, 16, 5, "hello");
	PutEntry(40, 13, BLOCK_SIZE - 40, 6, "world1");
}

static void NameOverrunsBlock(void)
{
	PutEntry(0, 2, BLOCK_SIZE - 12, 1, ".");
	PutEntry(BLOCK_SIZE - 12, 12, 12, 10, "abcd");
}

static void HeaderOverrunsBlock(void)
{
	PutEntry(0, 2, BLOCK_SIZE - 2, 1, ".");
}

static void ShortEntry(void)
{
	PutEntry(0, 2, 4, 1, ".");
}

static void EntryOverrunsBlock(void)
{
	PutEntry(0, 2, 12, 1, ".");
	PutEntry(12, 12, BLOCK_SIZE, 1, "x");
}

int main(void)
{
	Expect("a name in a valid block", Normal, "world1", 40, 0);
	Expect("a name missing from a valid block", Normal, "world", 0, 3);
	Expect("a name running past the end of the block", NameOverrunsBlock, "abcdefghij", 0, 4);
	Expect("an entry header past the end of the block", HeaderOverrunsBlock, "x", 0, 4);
	Expect("an entry shorter than its header", ShortEntry, "x", 0, 4);
	Expect("an entry longer than the rest of the block", EntryOverrunsBlock, "y", 0, 4);
	printf("6 cases, %d failed\n", Failures);
	return Failures != 0;
}
