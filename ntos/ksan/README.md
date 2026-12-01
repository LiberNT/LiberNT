# AMD64 kernel sanitizers

From the LiberNT source root in RosBE, configure a checked build and build the kernel and drivers.

```sh
./configure.sh --no-feeds-update -a amd64 -DCMAKE_BUILD_TYPE=Debug \
    -DENABLE_KERNEL_ASAN=ON -DENABLE_KERNEL_KCSAN=ON \
    -DENABLE_KERNEL_UBSAN=ON -DENABLE_ROSTESTS=ON
ninja -C output-Clang-amd64-debug kernel-sanitized-drivers kmtest ntfs_apitest
```

The two access sanitizers are independently selectable. The project uses the RosBE Clang frontend to emit outlined callbacks for PE/COFF. The kernel provides the callbacks to source-built drivers. Use the kernel and drivers from the same configuration.

**KASan** checks instrumented loads, stores and memory intrinsics against executive pool allocations. It tracks the requested size, right redzone and freed blocks until reuse. Shadow memory uses one byte per eight pool bytes. The kernel allocates resident shadow pages as pool backing grows. Stack objects, globals, DMA and accesses in assembly are outside this implementation. A violation stops the kernel with `KASAN_ILLEGAL_ACCESS`. The four parameters give the first invalid address, access size, caller, and shadow code with bit 8 set for a write. [Microsoft bug check reference](https://learn.microsoft.com/en-us/windows-hardware/drivers/debugger/bug-check-0x1f2--kasan-illegal-access)

**KCSAN** uses ThreadSanitizer compiler callbacks to sample overlapping kernel accesses from different CPUs. The sampling window is bounded and opens at passive IRQL. Volatile accesses can match an existing watchpoint. Native atomic operations retain their original instructions. A system thread prints both access sites through the kernel debugger. Sampling can miss a race. This detector does not maintain a full happens-before history.

The sanitizer runtime, allocator internals and debugger reporting path have instrumentation exclusions. Shared user/kernel libraries normally retain their existing build. NTFS gets a separate instrumented build of its shared filesystem engine.

For a host check, run `python3 modules/rostests/tests/ksan/run.py` with Clang. In a two-CPU AMD64 guest, run `kmtest KernelPoolShadow`, `kmtest KernelRaceSampling`, `kmtest KubsanHandlers`, and `ntfs_apitest AppendWrite`. The race test issues conflicting callbacks on two CPUs against a private sample address and checks that the runtime recorded the overlap.
