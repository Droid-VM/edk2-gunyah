// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef KERNEL_FIXUPS_H_
#define KERNEL_FIXUPS_H_

#define MEMORY_MAP_BUFFER_SIZE  SIZE_128KB

/**
  Adapt the Windows kernel that the loader has just placed in memory to GenieZone.

  Runs inside ExitBootServices, so it must not allocate: the caller provides the memory map buffer.

  @param[in] CpusParked  The secondary CPUs wait at their mailboxes.
**/
VOID
FixUpWindowsKernel (
  IN VOID     *MapBuffer,
  IN UINTN    MapBufferSize,
  IN BOOLEAN  CpusParked
  );

#endif
