/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright 2026 Ahmed ARIF */
#ifndef _ROS_CI_H_
#define _ROS_CI_H_

#include <stddef.h>
#include <stdint.h>

typedef int (*CI_READ_FILE)(void *Context, uint64_t Offset, void *Buffer, size_t Length);

/* The caller supplies an immutable file and seconds since 1970 UTC. */
int CiVerifyMicrosoftImage(CI_READ_FILE Read, void *Context, uint64_t Size, uint64_t Now);
int CiSha256(const unsigned char *Data, size_t Size, unsigned char Digest[32]);
int CiHashFile(CI_READ_FILE Read, void *Context, uint64_t Size, unsigned char Digest[32]);
/* The Authenticode digest of a PE image, signed or not, in SHA-256 or SHA-1. */
int CiImageDigest(CI_READ_FILE Read, void *Context, uint64_t Size, int Sha1, unsigned char Digest[64]);
/* Whether a Microsoft-signed catalog lists the image with one of these digests. */
int CiCatalogListsImage(const unsigned char *Catalog, size_t CatalogSize, const unsigned char Sha256[32],
                        const unsigned char Sha1[20], uint64_t Now);
/* Hashes a PE image as signing leaves it unchanged: no CheckSum, certificate entry, certificate or trailing zeros. */
int CiCatalogImage(CI_READ_FILE Read, void *Context, uint64_t Size, uint64_t *Extent, unsigned char Digest[32]);

/* Allocation is supplied by the kernel or the host test runner. */
void *CiAllocate(size_t Count, size_t Size);
void CiFree(void *Allocation);

#endif
