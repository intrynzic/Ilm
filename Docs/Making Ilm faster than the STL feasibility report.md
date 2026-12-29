# Making Ilm faster than the STL: feasibility report

For Adam · 29 December 2026 · Ilm at commit d8f81c9

## Verdict

Yes, but how much depends on what you are willing to give up.

| Goal | Feasible? | Realistic gain over std::shared\_ptr |
| --- | --- | --- |
| Same semantics (thread-safe, weak refs, type erasure), faster create/destroy | Yes | Roughly 1.2–1.6x, from a small prototype |
| Same semantics, faster copy/destroy while threads are running | Barely | About parity. Two atomic read-modify-writes set the floor |
| Thread-confined reference type | Yes, dramatically | About 2x over libstdc++ with no threads started, 25–40x once it uses atomics |
| Pooled allocation | Yes, dramatically | About 8–10x on create/destroy in the best case |
| Intrusive, move-heavy code | Yes | Half the handle size. Move round trip was 2.4x faster in your MSVC run |

So “dramatically faster” is achievable as a set of opt-in types that each promise less than shared\_ptr. It is not achievable as a drop-in replacement with identical guarantees.

## Where Ilm stands today

Medians from the results committed in your repo, in ns per operation (lower is better).

| Benchmark | Linux: make\_shared | Linux: CreateRef | MSVC: make\_shared | MSVC: CreateRef |
| --- | --- | --- | --- | --- |
| create/destroy, 64 B | 13.5 | 24.8 | 59.6 | 60.6 |
| copy/destroy | 6.4 | 12.3 | 11.4 | 11.1 |
| copy assign | 3.2 | 11.7 | 11.0 | 11.6 |
| weak create | 3.3 | 12.3 | 11.1 | 11.4 |
| weak lock | 11.2 | 15.9 | 14.5 | 14.7 |
| contended copy, 1 thread | 21.8 | 16.3 | 12.9 | 11.1 |

On MSVC you are already level with the STL in most rows. On Linux you lose the single-threaded rows because the standard library skips atomics when it can, and your run allowed that. In the contended benchmark, where a real thread is running, Ilm was ahead at one thread.

The Linux run has no intrusive results, so it is worth re-running.

## Why the STL is fast

- **One allocation with make\_shared.** Object and control block sit together, so there is one malloc, one free and good locality. CreateRef already matches this, byte for byte in your memory results.
- **Skipping atomics in single-threaded processes (libstdc++).** If no second thread exists, counts are updated with plain arithmetic. MSVC does not do this, which explains much of the gap between your two platforms.
- **A fast path on the last release (libstdc++).** When strong and weak counts show a sole owner, it reads them once and destroys without any atomic read-modify-write. Ilm always does two: one in DecRef, one in DecWeakRef.
- **Cheap moves and dereferences.** The handle holds the object pointer directly. Your results show Ilm at parity on both, except MSVC intrusive moves, where it is ahead.
- **Years of compiler and allocator tuning.** The malloc underneath is good at repeated same-size requests.

## Where the STL falls short

- **You pay for thread safety you may not need.** There is no standard thread-confined shared pointer. The libstdc++ shortcut disappears as soon as any thread starts.
- **The handle is two pointers.** 16 bytes on 64-bit, which halves how many fit in a cache line. shared\_ptr has no intrusive form.
- **Weak support is always paid for.** Every block carries a weak count, and with make\_shared a surviving weak\_ptr keeps the whole object’s memory allocated.
- **Type erasure costs an indirect call** on destruction, and a vtable pointer in every block.
- **Contention.** Every copy of one object writes one cache line. In your Linux run, a copy went from about 20 ns at one thread to about 195 ns at four. Ilm has exactly the same problem.

## What I measured

I wrote stripped-down prototypes and ran them beside your header: GCC 13.3, -O3, a single-core cloud VM, best of 15 rounds, 64-byte payload, two runs. Figures below are the range once a thread has been started. Treat them as direction, not as results for your machines.

| Variant | create/destroy (ns) | copy/destroy (ns) |
| --- | --- | --- |
| std::make\_shared | 15.7 | 19.6 |
| ilm::CreateRef | 18.7–23.6 | 12.6–15.4 |
| Prototype: sole-owner fast path | 10.0–12.2 | 15.6–19.7 |
| Prototype: fast path plus free list | 1.4–1.6 | 15.5–19.8 |
| Prototype: non-atomic count | 10.4–13.4 | 0.5–0.6 |

Before any thread started, make\_shared copied in 1.0–1.3 ns through the libstdc++ shortcut.

- The prototypes have no virtual dispatch, weak API or aliasing, so a full version will give back some of the gain.
- The free list is a best case: same thread, last-in first-out, no handling of cross-thread frees.
- The copy column swings between builds and variants that run the same code, so differences of a few ns there are noise.

## Optimizations, in order of value

### 1. Fix correctness first

intr::Ref’s aliasing constructor is broken. It adds a reference to the owner but stores only the member pointer, so the destructor releases the member instead. I reproduced a leak of the owner with AddressSanitizer. If the member were held by no one else in a different way, the same mismatch could also delete memory that was never separately allocated. A one-pointer handle cannot alias safely: either remove these constructors or restrict aliasing to ilm::Ref.

Also skim Docs/REPORT.md for anything still open before benchmarking new designs. I did not re-check those findings.

### 2. Sole-owner fast path (cheap, high value)

In DecRef, load the packed count with acquire. If it equals one strong and one weak, call DestroyObject and delete the block directly. No other handle exists that could change it. You already pack both counts into one 64-bit atomic, so this is a few lines.

### 3. Stop counting from zero in intr::RefCounted

The count starts at 0, so CreateRef does an atomic increment on a brand new object. Start at 1 and add a private “adopt” constructor that does not increment. Then apply the same sole-owner check in Release.

### 4. A thread-confined type (largest copy gain)

Add LocalRef and LocalWeakRef, or a counter policy on the control block. Prefer distinct types: a LocalRef then cannot silently convert into a thread-safe Ref. C++ will not stop you sending one to another thread, so add a debug-only owner-thread assert.

### 5. Pooled allocation (largest create gain)

Give control blocks a size-class pool, or let CreateRef accept an allocator (std::allocate\_shared already does, so benchmark against that too). Decide up front how a block freed on another thread gets home. That is the hard part, and where a naive pool loses its advantage.

### 6. Remove the virtual calls

Replace the vtable with one function pointer taking an operation code (destroy object, free block). Skip it entirely for trivially destructible objects. This is mostly an instruction-count and code-size win, so measure before keeping it.

### 7. Smaller items

- Try Clang’s \[\[clang::trivial\_abi\]\] so handles pass in registers. It changes when parameters are destroyed, and it is not portable.
- Use acq\_rel only where needed: release on decrement plus an acquire fence before destruction. This matters on ARM and makes no real difference on x86.
- Document that hot code should pass const Ref& or a raw pointer. The fastest count update is the one you never make.

## Design choices you need to make

| Decision | Options | My recommendation |
| --- | --- | --- |
| Compatibility promise | Drop-in shared\_ptr equivalent, or a family of specialized types | Family. It is the only route to large gains |
| Thread safety | Always atomic, runtime detection, or separate types | Separate types. Predictable and benchmarkable |
| Weak references | Always, or opt-in | Opt-in for intrusive and local types |
| Aliasing and custom deleters | Keep everywhere, or only on Ref | Only on Ref |
| Allocation | Global new, user allocator, or built-in pool | Allocator hook first, pool second |
| Handle size | 16 or 8 bytes | 8 for intrusive and engine object types |
| Contended objects | Ignore, or biased/deferred counting | Ignore for now. It is a research-sized project |

For your game engine work, generational handles into typed arrays are also worth weighing: no counting at all, but explicit ownership by the container. That is a different abstraction from a smart pointer, so keep it separate from Ref.

## How to prove it

1. Report two modes on every platform: fast path allowed and not allowed. Comparing only one of them misleads in one direction or the other.
2. Add allocate\_shared with a pool resource, and boost::intrusive\_ptr, as baselines.
3. Add a cross-thread create-here, destroy-there benchmark before writing a pool.
4. Pin cores and run one change at a time, keeping only what moves the medians.
5. Run ASan and TSan on every counting change. Do not accept a speed gain that has not passed both.

## Suggested order

Aliasing fix, then items 2 and 3, then re-benchmark. Add the local type next. Build the pool only if your real workload allocates often enough to show up in a profile.
