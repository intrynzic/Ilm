/**************************************************************************
 * Intrynzic Lifetime Manager: https://github.com/intrynzic/Ilm
 *
 * A single-header library implemented in C++23 for managing the lifetimes
 * and ownership semantics of memory resources.
 * ------------------------------------------------------------------------
 *
 * Copyright 2026 Intrynzic Software
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * https://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 **************************************************************************/
#pragma once

// The ILM_NO_UNIQUE_ADDRESS attribute allows a member variable's address space be
// overwritten by the compiler if it wasn't initialized during class instantiation.
// This is used by Scope & PtrControlBlock to remove the deleter member from its memory layout
// when its use is not required. Essentially, ths serves as a cleaner,
// composition-based replacement for the Empty Base Class Optimization used
// by std::unique_ptr for its deleters.
#if defined(_MSC_VER)
#    define ILM_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
#    define ILM_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif

#ifdef ILM_BUILD_MODULE
#    define ILM_EXPORT export
// `import std;` lives in Ilm.cppm: GCC rejects imports that come from an #include.
#else
#    define ILM_EXPORT
#    include <atomic>
#    include <compare>
#    include <concepts>
#    include <cstdint>
#    include <functional>
#    include <limits>
#    include <memory>
#    include <ostream>
#    include <type_traits>
#    include <utility>
#endif


namespace ilm
{
    using std::uint32_t;
    using std::uint64_t;

    ILM_EXPORT template <typename T>
    struct DefaultDelete;

    ILM_EXPORT template <typename T, typename D>
    class Scope;

    ILM_EXPORT template <typename T>
    class Ref;

    ILM_EXPORT template <typename T>
    class UnsafeRef;

    ILM_EXPORT template <typename T>
    class WeakRef;

    namespace intr
    {
        ILM_EXPORT template <typename Derived>
        class RefCounted;

        ILM_EXPORT template <typename T>
        class Ref;
    }  // namespace intr

    // TODO(Adam): Move IntrusivelyCountable out of detail, make it public-facing,
    // possibly rename it. Don't forget to export it.
    namespace detail
    {
        // T statically-inherits from ilm::intr::RefCounted.
        template <typename T>
        concept IntrusivelyCountable =
            requires(std::remove_const_t<T>& ref) {
                typename std::remove_const_t<T>::RefCountedType;
                ref.AddRef();
                ref.Release();
                ref.RefCount();
            } && std::derived_from<T, typename T::RefCountedType>
            && std::derived_from<T, intr::RefCounted<typename T::RefCountedType>>;
    }  // namespace detail

    // Deduces ilm::Ref or ilm::intr::Ref based off the template type.
    ILM_EXPORT template <typename T>
    using AutoRef = std::conditional_t<detail::IntrusivelyCountable<T>, intr::Ref<T>, Ref<T>>;

    // Contains internal implementation details.
    namespace detail
    {
        // T2* can be implicitly converted to T* if it:
        // - Is public unambiguous base class
        // - Is the same type
        // - Has added cv-qualifiers
        template <typename T2, typename T>
        concept PtrConvertibleTo = std::convertible_to<T2*, T*>;

        // Gates operator-> / operator* so that Ref<void> / Scope<void> remain usable.
        template <typename T>
        concept NonVoid = !std::same_as<T, void>;

        // Gates CreateScope / CreateRef (array types are not supported yet).
        // TODO(Adam): Add support for arrays!
        template <typename T>
        concept NonArray = !std::is_array_v<T>;

        // T2 is the same type as T (ignoring cv) or T has a virtual destructor, so deleting a T2 through a T* is
        // well-defined. This is meant to guard against UB during delete.
        template <typename T, typename T2>
        constexpr bool IsSafeToDeleteAs = std::is_same_v<std::remove_cv_t<T>, std::remove_cv_t<T2>>
                                          || std::has_virtual_destructor_v<T>;

        // Base case template for checking if a type is an instantiation of Ref or intr::Ref.
        template <typename T>
        constexpr bool IsStronglyCounted = false;

        // Ref<T> is strongly refcounted.
        template <typename T>
        constexpr bool IsStronglyCounted<Ref<T>> = true;

        // intr::Ref<T> is strongly refcounted.
        template <typename T>
        constexpr bool IsStronglyCounted<intr::Ref<T>> = true;

        // T is wrapped into an instantiation of a strongly refcounted type.
        template <typename T>
        concept StronglyCounted = IsStronglyCounted<T>;

        // Base case template for checking if a type is an instantiation of Ref/intr::Ref/WeakRef.
        template <typename T>
        constexpr bool IsRefLike = false;

        // Ref<T> is an instantiation of Ref.
        template <typename T>
        constexpr bool IsRefLike<Ref<T>> = true;

        // intr::Ref<T> is an instantiation of intr::Ref.
        template <typename T>
        constexpr bool IsRefLike<intr::Ref<T>> = true;

        // WeakRef<T> is an instantiation of WeakRef which is RefLike.
        template <typename T>
        constexpr bool IsRefLike<WeakRef<T>> = true;

        // NOTE(Adam): We don't specialize this for UnsafeRef or provide comparison
        //             operator overloads as they should never be required!
        //             UnsafeRef should be hard and unappealing to use.

        // UnsafeRef<T> is an instantiation of UnsafeRef which is RefLike.
        // template <typename T>
        // constexpr bool IsRefLike<UnsafeRef<T>> = true;

        // T is wrapped into an instantiation of Ref, intr::Ref, WeakRef or UnsafeRef.
        template <typename T>
        concept RefLike = IsRefLike<T>;

        // Base class for the control block used by RefLike pointers.
        // Strong and weak reference counts are stored in a single atomic uint64 - 32 bits each for strong & weak refs.
        //
        // TODO(Adam): Can we pass the DestroyObject function as a template param?
        class ControlBlockBase
        {
        private:
            static inline constexpr uint64_t STRONG_MASK = std::numeric_limits<uint32_t>::max();
            static inline constexpr uint64_t WEAK_SHIFT  = 32ull;
            static inline constexpr uint64_t WEAK_MASK   = STRONG_MASK << WEAK_SHIFT;
            static inline constexpr uint64_t MAX_REFS    = std::numeric_limits<int32_t>::max();

        public:
            virtual constexpr ~ControlBlockBase()           = default;
            virtual constexpr void DestroyObject() noexcept = 0;

            uint32_t GetStrongs() const noexcept
            {
                return static_cast<uint32_t>(m_PackedCounts.load(std::memory_order_acquire) & STRONG_MASK);
            }

            uint32_t GetWeaks() const noexcept
            {
                // Subtracts the single weak ref held by all the strong refs.
                const uint64_t packed = m_PackedCounts.load(std::memory_order_acquire);
                return static_cast<uint32_t>((packed >> WEAK_SHIFT) - (((packed & STRONG_MASK) != 0) ? 1 : 0));
            }

            void IncRef() noexcept
            {
                const uint64_t prev = m_PackedCounts.fetch_add(1ull, std::memory_order_relaxed);

                // This path should never execute unless there's a bug in the client program
                // Ideally you would never surpass 2.1 billion references.
                //
                // We implement the overfow safety this way instead of using a CAS loop to
                // avoid the retry-cost.
                if ((prev & STRONG_MASK) >= MAX_REFS) [[unlikely]]
                    std::abort();
            }

            // Takes a strong reference only if the object is still alive.
            bool TryIncRef() noexcept
            {
                // CAS Loop, makes WeakRef locking safe against concurrent destruction.
                // TODO(Adam): Investigate replacing this CAS loop with sticky fetch_or

                uint64_t packed = m_PackedCounts.load(std::memory_order_relaxed);
                if ((packed & STRONG_MASK) >= MAX_REFS) [[unlikely]]
                    std::abort();

                while ((packed & STRONG_MASK) != 0)
                {
                    if (m_PackedCounts.compare_exchange_weak(
                            packed,
                            packed + 1,
                            std::memory_order_acq_rel,
                            std::memory_order_relaxed
                        ))
                        return true;
                }

                return false;
            }

            void DecRef() noexcept
            {
                const uint64_t prev = m_PackedCounts.fetch_sub(1ull, std::memory_order_acq_rel);
                if ((prev & STRONG_MASK) != 1)
                    return;

                DestroyObject();

                // No weak refs existed when the last strong ref was decremented, so we can skip the second RMW.
                if ((prev >> WEAK_SHIFT) == 1)
                    delete this;
                else
                    DecWeakRef();
            }

            void IncWeakRef() noexcept
            {
                const uint64_t prev = m_PackedCounts.fetch_add(1ull << WEAK_SHIFT, std::memory_order_relaxed);

                // This path should never execute unless there's a bug in the client program
                // Ideally you would never surpass 2.1 billion references.
                //
                // We implement the overfow safety this way instead of using a CAS loop to
                // avoid the retry-cost.
                if ((prev >> WEAK_SHIFT) >= MAX_REFS) [[unlikely]]
                    std::abort();
            }

            void DecWeakRef() noexcept
            {
                const uint64_t packed  = m_PackedCounts.fetch_sub(1ull << WEAK_SHIFT, std::memory_order_acq_rel);
                const uint64_t strongs = packed & STRONG_MASK;
                const uint64_t weaks   = packed >> WEAK_SHIFT;

                // Only delete if this was the last weak ref AND no strong refs remain.
                if ((weaks == 1) && (strongs == 0))
                    delete this;
            }

        private:
            // Stores the combined strong and weak reference counts in a single u64.
            //  - Low 32 bits: strong count
            //  - High 32 bits: weak count
            //
            // We chose this approach over using two separate u32s because it allows us to
            // access both counts in a single atomic op - rather than two separate ops.
            //
            // The current implementation requires the strong & weak counts to be default-initialized to 1.
            // Strong owners collectively hold one weak ref - which we don't expose externally.
            std::atomic<uint64_t> m_PackedCounts = (1ull << WEAK_SHIFT) | 1ull;
        };

        // This control block manages a separately allocated object and its deleter.
        // Used by ilm::Ref(T*), and typically incurs two allocations to construct.
        template <typename T, typename D /* = DefaultDelete<T> */>
        class PtrControlBlock final : public ControlBlockBase
        {
        public:
            constexpr PtrControlBlock(T* ptr, D deleter) noexcept
                : m_Ptr(ptr), m_Deleter(std::move(deleter))
            {
            }

            virtual constexpr void DestroyObject() noexcept override { m_Deleter(m_Ptr); }

        private:
            T* m_Ptr;
            ILM_NO_UNIQUE_ADDRESS D m_Deleter{};
        };

        // This control block owns the managed object.
        // Used by ilm::CreateRef() and incurs one allocation to construct.
        template <typename T>
        class StorageControlBlock final : public ControlBlockBase
        {
        public:
            template <typename... Args>
            constexpr explicit StorageControlBlock(Args&&... args)
            {
                std::construct_at(std::addressof(m_Storage.Value), std::forward<Args>(args)...);
            }

            virtual constexpr void DestroyObject() noexcept override
            {
                std::destroy_at(std::addressof(m_Storage.Value));
            }

            constexpr T* GetPtr() noexcept { return std::addressof(m_Storage.Value); }

        private:
            union Storage
            {
                constexpr Storage() noexcept
                    : Empty{}
                {
                }

                // DestroyObject cleans up Value
                constexpr ~Storage() { }

                std::remove_cv_t<T> Value;
                char Empty;
            } m_Storage;
        };

        // Type flag to indicate that we're using the StorageControlBlock scheme with In-place construction inside of a
        // variadic function.
        struct InPlaceConstructorTag
        {
        };

        // Type flag to indicate that we're using the intrusive ref adopt constructor - can only be called from
        // CreateRef. This is used to skip the first atomic increment on pointer creation since the refcount starts
        // at 1.
        struct AdoptConstructorTag
        {
        };

        // Base class for Ref, UnsafeRef and WeakRef
        // std::remove_extent<> will need to be used in future to support array types.
        template <typename T>
        class RefBase
        {
        protected:
            constexpr RefBase(std::nullptr_t) noexcept
                : m_Ptr(nullptr), m_Block(nullptr)
            {
            }

            constexpr RefBase()  = default;
            constexpr ~RefBase() = default;

        public:
            RefBase(const RefBase&)            = delete;
            RefBase& operator=(const RefBase&) = delete;

        protected:
            constexpr T* GetRaw() const noexcept { return m_Ptr; }

            constexpr void SwapImpl(RefBase& other) noexcept
            {
                std::swap(m_Ptr, other.m_Ptr);
                std::swap(m_Block, other.m_Block);
            }

            constexpr uint32_t RefCountImpl() const noexcept { return m_Block ? m_Block->GetStrongs() : 0; }

            constexpr uint32_t WeakRefCountImpl() const noexcept { return m_Block ? m_Block->GetWeaks() : 0; }

            constexpr void IncRefImpl() noexcept
            {
                if (m_Block)
                    m_Block->IncRef();
            }

            constexpr void DecRefImpl() noexcept
            {
                if (m_Block)
                    m_Block->DecRef();
            }

            constexpr void IncWeakRefImpl() noexcept
            {
                if (m_Block)
                    m_Block->IncWeakRef();
            }

            constexpr void DecWeakRefImpl() noexcept
            {
                if (m_Block)
                    m_Block->DecWeakRef();
            }

            template <typename... Args>
            constexpr void ConstructInPlace(Args&&... args)
            {
                auto* block = new StorageControlBlock<T>(std::forward<Args>(args)...);
                m_Ptr       = block->GetPtr();
                m_Block     = block;
            }

            template <typename T2, typename D>
            constexpr void ConstructFromRaw(T2* ptr, D deleter)
            {
                m_Ptr   = static_cast<T*>(ptr);
                m_Block = nullptr;

                if (!ptr)
                    return;

                try
                {
                    m_Block = new PtrControlBlock<T2, D>(ptr, std::move(deleter));
                }
                catch (...)
                {
                    // deleter is still intact here.
                    deleter(ptr);
                    throw;
                }
            }

            template <typename T2>
            constexpr void ConstructFromRaw(T2* ptr)
            {
                ConstructFromRaw(ptr, DefaultDelete<T2>{});
            }

            template <typename T2, typename T3>
            constexpr void AliasConstructFrom(T2* ptr, const Ref<T3>& ref) noexcept
            {
                m_Ptr   = static_cast<T*>(ptr);
                m_Block = ref.m_Block;

                // Guard against incrementing if we alias-constructed from an empty ref
                if (m_Block)
                    IncRefImpl();
            }

            template <typename T2, typename T3>
            constexpr void MoveAliasConstructFrom(T2* ptr, Ref<T3>&& ref) noexcept
            {
                m_Ptr   = static_cast<T*>(ptr);
                m_Block = ref.m_Block;

                ref.m_Ptr   = nullptr;
                ref.m_Block = nullptr;
            }

            template <typename T2>
            constexpr void MoveConstructFrom(RefBase<T2>&& ptr) noexcept
            {
                m_Ptr   = static_cast<T*>(ptr.m_Ptr);
                m_Block = ptr.m_Block;

                ptr.m_Ptr   = nullptr;
                ptr.m_Block = nullptr;
            }

            template <typename T2>
            constexpr void CopyConstructFrom(const Ref<T2>& ref) noexcept
            {
                m_Ptr   = static_cast<T*>(ref.m_Ptr);
                m_Block = ref.m_Block;

                IncRefImpl();
            }

            template <typename T2>
            constexpr void WeaklyConstructFrom(const RefBase<T2>& ptr) noexcept
            {
                m_Ptr   = static_cast<T*>(ptr.m_Ptr);
                m_Block = ptr.m_Block;

                IncWeakRefImpl();
            }

            template <typename T2>
            constexpr void ConstructFromWeak(const WeakRef<T2>& weak) noexcept
            {
                // We cannot create a strong reference to the resource if it was already deleted
                if (!weak.m_Block || !weak.m_Block->TryIncRef())
                {
                    m_Ptr   = nullptr;
                    m_Block = nullptr;
                    return;
                }

                m_Ptr   = static_cast<T*>(weak.m_Ptr);
                m_Block = weak.m_Block;
            }

            template <typename T2>
            constexpr void UnsafelyConstructFrom(const RefBase<T2>& ptr) noexcept
            {
                m_Ptr   = static_cast<T*>(ptr.m_Ptr);
                m_Block = ptr.m_Block;
            }

        private:
            T* m_Ptr                  = nullptr;
            ControlBlockBase* m_Block = nullptr;

        private:
            template <typename T2>
            friend class RefBase;

            friend class Ref<T>;
            friend class WeakRef<T>;
        };

        // Build the result of a RefCast. ilm::Ref aliases the source's control block.
        template <typename Wanted, typename T>
        [[nodiscard]] AutoRef<Wanted> CastCopy(Wanted* ptr, const Ref<T>& ref) noexcept
        {
            return AutoRef<Wanted>(ptr, ref);
        }

        template <typename Wanted, typename T>
        [[nodiscard]] AutoRef<Wanted> CastMove(Wanted* ptr, Ref<T>&& ref) noexcept
        {
            return AutoRef<Wanted>(ptr, std::move(ref));
        }

        // intr::Ref counts inside the object, so the result must point at that same object.
        template <typename Wanted, typename T>
        [[nodiscard]] AutoRef<Wanted> CastCopy(Wanted* ptr, const intr::Ref<T>&) noexcept
        {
            static_assert(IntrusivelyCountable<Wanted>, "intr::Ref can only be cast to an intrusively counted type!");
            return AutoRef<Wanted>(ptr);
        }

        template <typename Wanted, typename T>
        [[nodiscard]] AutoRef<Wanted> CastMove(Wanted* ptr, intr::Ref<T>&& ref) noexcept
        {
            static_assert(IntrusivelyCountable<Wanted>, "intr::Ref can only be cast to an intrusively counted type!");

            AutoRef<Wanted> result(ptr);
            ref.Reset();
            return result;
        }
    }  // namespace detail

    ILM_EXPORT template <typename T>
    struct DefaultDelete
    {
        constexpr DefaultDelete() noexcept = default;

        // DefaultDelete<Derived> converts to DefaultDelete<Base>, but only if that is safe.
        template <detail::PtrConvertibleTo<T> T2>
        constexpr DefaultDelete(const DefaultDelete<T2>&) noexcept
        {
            static_assert(
                detail::IsSafeToDeleteAs<T, T2>,
                "Deleting a derived type through a base requires a virtual destructor!"
            );
        }

        constexpr void operator()(T* ptr) const noexcept
        {
            static_assert(!std::is_void_v<T>, "Cannot delete a void pointer!");
            static_assert(sizeof(T) > 0, "Cannot delete an incomplete type!");
            delete ptr;
        }
    };

    ILM_EXPORT template <typename T, typename D = DefaultDelete<T>>
    class Scope
    {
    public:
        constexpr explicit Scope(T* ptr, D deleter) noexcept
            : m_Ptr(ptr), m_Deleter(std::move(deleter))
        {
        }

        constexpr explicit Scope(T* ptr) noexcept
            : m_Ptr(ptr)
        {
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr explicit Scope(T2* ptr) noexcept
            : m_Ptr(ptr)
        {
            AssertSafeDelete<T2>();
        }

        template <detail::PtrConvertibleTo<T> T2, typename D2>
            requires std::is_constructible_v<D, D2&&>
        constexpr Scope(Scope<T2, D2>&& scope) noexcept
            : m_Ptr(scope.Release()), m_Deleter(std::move(scope.m_Deleter))
        {
        }

        template <detail::PtrConvertibleTo<T> T2, typename D2>
            requires std::is_assignable_v<D&, D2&&>
        constexpr Scope& operator=(Scope<T2, D2>&& scope) noexcept
        {
            Reset(scope.Release());
            m_Deleter = std::move(scope.m_Deleter);
            return *this;
        }

        constexpr Scope(Scope&& scope) noexcept
            : m_Ptr(scope.Release()), m_Deleter(std::move(scope.m_Deleter))
        {
        }

        constexpr Scope& operator=(Scope&& scope) noexcept
        {
            Reset(scope.Release());
            m_Deleter = std::move(scope.m_Deleter);
            return *this;
        }

        constexpr Scope(std::nullptr_t) noexcept
            : m_Ptr(nullptr)
        {
        }

        constexpr Scope& operator=(std::nullptr_t) noexcept
        {
            Reset();
            return *this;
        }

        Scope(Scope&)            = delete;
        Scope& operator=(Scope&) = delete;

        constexpr Scope() = default;

        constexpr ~Scope() noexcept
        {
            if (m_Ptr)
                m_Deleter(m_Ptr);
        }

        constexpr void Swap(Scope& scope) noexcept
        {
            std::swap(m_Ptr, scope.m_Ptr);
            std::swap(m_Deleter, scope.m_Deleter);
        }

        constexpr void Reset(T* newPtr) noexcept
        {
            // Replaces the owned pointer but preserves the deleter.
            if (T* old = std::exchange(m_Ptr, newPtr))
                m_Deleter(old);
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr void Reset(T2* newPtr) noexcept
        {
            AssertSafeDelete<T2>();
            Reset(static_cast<T*>(newPtr));
        }

        constexpr void Reset() noexcept { Reset(static_cast<T*>(nullptr)); }

        [[nodiscard("Discarding a released resource leaks the resource!")]]
        constexpr T* Release() noexcept
        {
            return std::exchange(m_Ptr, nullptr);
        }

        constexpr T* Raw() const noexcept { return m_Ptr; }

        constexpr D& GetDeleter() noexcept { return m_Deleter; }

        constexpr const D& GetDeleter() const noexcept { return m_Deleter; }

        constexpr bool Valid() const noexcept { return Raw() != nullptr; }

        constexpr explicit operator bool() const noexcept { return Valid(); }

        constexpr T* operator->() const noexcept
            requires detail::NonVoid<T>
        {
            return Raw();
        }

        constexpr std::add_lvalue_reference_t<T> operator*() const noexcept
            requires detail::NonVoid<T>
        {
            return *Raw();
        }

    private:
        // A custom deleter takes responsibility for what it deletes. DefaultDelete needs the virtual destructor.
        template <typename T2>
        static constexpr void AssertSafeDelete() noexcept
        {
            if constexpr (std::is_same_v<D, DefaultDelete<T>>)
                static_assert(
                    detail::IsSafeToDeleteAs<T, T2>,
                    "Scope<Base> can only own a derived type if Base has a virtual destructor!"
                );
        }

    private:
        template <typename T2, typename D2>
        friend class Scope;

    private:
        T* m_Ptr = nullptr;
        ILM_NO_UNIQUE_ADDRESS D m_Deleter{};
    };

    ILM_EXPORT template <detail::NonArray T, typename... Args>
    [[nodiscard("Discarding a Scope leaks the resource!")]]
    constexpr Scope<T> CreateScope(Args&&... args)
    {
        return Scope<T>(new T(std::forward<Args>(args)...));
    }

    ILM_EXPORT template <typename Wanted, typename T, typename D>
    [[nodiscard]] Wanted* GetScopeBaseTypePtr(const Scope<T, D>& scope) noexcept
    {
        return static_cast<Wanted*>(scope.Raw());
    }

    ILM_EXPORT template <typename T>
    class Ref : public detail::RefBase<T>
    {
    public:
        constexpr explicit Ref(T* ptr) { this->ConstructFromRaw(ptr); }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr explicit Ref(T2* ptr)
        {
            this->ConstructFromRaw(ptr);
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr explicit Ref(const WeakRef<T2>& weak) noexcept
        {
            this->ConstructFromWeak(weak);
        }

        constexpr explicit Ref(const WeakRef<T>& weak) noexcept { this->ConstructFromWeak(weak); }

        template <typename T2, typename T3>
        constexpr Ref(T2* newPtr, const Ref<T3>& owner) noexcept
        {
            this->AliasConstructFrom(newPtr, owner);
        }

        template <typename T2, typename T3>
        constexpr Ref(T2* newPtr, Ref<T3>&& owner) noexcept
        {
            this->MoveAliasConstructFrom(newPtr, std::move(owner));
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr Ref(const Ref<T2>& ref) noexcept
        {
            this->CopyConstructFrom(ref);
        }

        constexpr Ref(const Ref& ref) noexcept { this->CopyConstructFrom(ref); }

        constexpr Ref& operator=(const Ref& other) noexcept
        {
            Ref(other).Swap(*this);
            return *this;
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr Ref& operator=(const Ref<T2>& other) noexcept
        {
            Ref(other).Swap(*this);
            return *this;
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr Ref(Ref<T2>&& ref) noexcept
        {
            this->MoveConstructFrom(std::move(ref));
        }

        constexpr Ref(Ref&& ref) noexcept { this->MoveConstructFrom(std::move(ref)); }

        constexpr Ref& operator=(Ref&& other) noexcept
        {
            Ref(std::move(other)).Swap(*this);
            return *this;
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr Ref& operator=(Ref<T2>&& other) noexcept
        {
            Ref(std::move(other)).Swap(*this);
            return *this;
        }

        constexpr Ref(std::nullptr_t) noexcept
            : detail::RefBase<T>(nullptr)
        {
        }

        constexpr Ref& operator=(std::nullptr_t) noexcept
        {
            Reset();
            return *this;
        }

        constexpr Ref() = default;
        constexpr ~Ref() noexcept { this->DecRefImpl(); }

        constexpr void Swap(Ref& other) noexcept
        {
            if (this != &other)
                this->SwapImpl(other);
        }

        constexpr void Reset(T* newPtr) { Ref(newPtr).Swap(*this); }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr void Reset(T2* newPtr)
        {
            Reset(static_cast<T*>(newPtr));
        }

        constexpr void Reset() noexcept { Reset(static_cast<T*>(nullptr)); }

        constexpr uint32_t RefCount() const noexcept { return this->RefCountImpl(); }

        constexpr bool Unique() const noexcept { return RefCount() == 1; }

        constexpr T* Raw() const noexcept { return this->GetRaw(); }

        constexpr bool Valid() const noexcept { return Raw() != nullptr; }

        constexpr explicit operator bool() const noexcept { return Valid(); }

        constexpr T* operator->() const noexcept
            requires detail::NonVoid<T>
        {
            return Raw();
        }

        constexpr std::add_lvalue_reference_t<T> operator*() const noexcept
            requires detail::NonVoid<T>
        {
            return *Raw();
        }

    private:
        template <typename... Args>
        constexpr explicit Ref(detail::InPlaceConstructorTag, Args&&... args)
        {
            this->ConstructInPlace(std::forward<Args>(args)...);
        }

        template <typename T2>
        friend class Ref;

        template <detail::NonArray T2, typename... Args>
        friend constexpr Ref<T2> CreateRef(Args&&...);
    };

    ILM_EXPORT template <detail::NonArray T, typename... Args>
    [[nodiscard("Discarding a Ref leaks the resource!")]]
    constexpr Ref<T> CreateRef(Args&&... args)
    {
        return Ref<T>(detail::InPlaceConstructorTag{}, std::forward<Args>(args)...);
    }

    ILM_EXPORT template <typename Wanted, typename T>
    [[nodiscard]] Wanted* GetRefBaseTypePtr(const Ref<T>& ref) noexcept
    {
        return static_cast<Wanted*>(ref.Raw());
    }

    namespace intr
    {
        // CRTP base class that enables a type to be intrusively-reference counted.
        ILM_EXPORT template <typename Derived>
        class RefCounted
        {
        public:
            using RefCountedType = Derived;

            // TODO(Adam): Rename to IncRef
            void AddRef() const noexcept { m_RefCount.fetch_add(1, std::memory_order_relaxed); }

            void Release() const noexcept
            {
                if (m_RefCount.fetch_sub(1u, std::memory_order_acq_rel) == 1)
                {
                    static_assert(
                        std::is_final_v<Derived> || std::has_virtual_destructor_v<Derived>,
                        "The derived class must be marked `final` or implement a virtual destructor!"
                    );
                    delete const_cast<Derived*>(static_cast<const Derived*>(this));
                }
            }

            uint32_t RefCount() const noexcept { return m_RefCount.load(std::memory_order_acquire); }

        protected:
            ~RefCounted() = default;

        private:
            constexpr RefCounted() = default;
            friend Derived;

        private:
            mutable std::atomic<uint32_t> m_RefCount = 1;
        };

        ILM_EXPORT template <typename T>
        class Ref
        {
        public:
            template <typename T2>
                requires detail::PtrConvertibleTo<T2, T> && detail::IntrusivelyCountable<T2>
            constexpr Ref(const Ref<T2>& ref) noexcept
                : m_Ptr(static_cast<T*>(ref.m_Ptr))
            {
                if (m_Ptr)
                    m_Ptr->AddRef();
            }

            constexpr Ref(const Ref& ref) noexcept
                : m_Ptr(ref.m_Ptr)
            {
                if (m_Ptr)
                    m_Ptr->AddRef();
            }

            constexpr Ref& operator=(const Ref& other) noexcept
            {
                Ref(other).Swap(*this);
                return *this;
            }

            template <typename T2>
                requires detail::PtrConvertibleTo<T2, T> && detail::IntrusivelyCountable<T2>
            constexpr Ref& operator=(const Ref<T2>& other) noexcept
            {
                Ref(other).Swap(*this);
                return *this;
            }

            template <typename T2>
                requires detail::PtrConvertibleTo<T2, T> && detail::IntrusivelyCountable<T2>
            constexpr Ref(Ref<T2>&& ref) noexcept
                : m_Ptr(static_cast<T*>(ref.m_Ptr))
            {
                ref.m_Ptr = nullptr;
            }

            constexpr Ref(Ref&& ref) noexcept
                : m_Ptr(ref.m_Ptr)
            {
                ref.m_Ptr = nullptr;
            }

            constexpr Ref& operator=(Ref&& other) noexcept
            {
                Ref(std::move(other)).Swap(*this);
                return *this;
            }

            template <typename T2>
                requires detail::PtrConvertibleTo<T2, T> && detail::IntrusivelyCountable<T2>
            constexpr Ref& operator=(Ref<T2>&& other) noexcept
            {
                Ref(std::move(other)).Swap(*this);
                return *this;
            }

            constexpr Ref(std::nullptr_t) noexcept
                : m_Ptr(nullptr)
            {
            }

            constexpr Ref& operator=(std::nullptr_t) noexcept
            {
                Reset();
                return *this;
            }

            constexpr Ref() = default;

            constexpr ~Ref() noexcept
            {
                if (m_Ptr)
                    m_Ptr->Release();
            }

            constexpr void Swap(Ref& other) noexcept
            {
                if (this != &other)
                    std::swap(m_Ptr, other.m_Ptr);
            }

            constexpr void Reset() noexcept { Ref(nullptr).Swap(*this); }

            constexpr uint32_t RefCount() const noexcept { return m_Ptr ? m_Ptr->RefCount() : 0; }

            constexpr bool Unique() const noexcept { return RefCount() == 1; }

            constexpr T* Raw() const noexcept { return m_Ptr; }

            constexpr bool Valid() const noexcept { return Raw() != nullptr; }

            constexpr explicit operator bool() const noexcept { return Valid(); }

            constexpr T* operator->() const noexcept
                requires detail::NonVoid<T>
            {
                return Raw();
            }

            constexpr std::add_lvalue_reference_t<T> operator*() const noexcept
                requires detail::NonVoid<T>
            {
                return *Raw();
            }

        private:
            template <typename T2>
                requires detail::PtrConvertibleTo<T2, T> && detail::IntrusivelyCountable<T2>
            constexpr explicit Ref(detail::AdoptConstructorTag, T2* ptr) noexcept
            {
                // The refcount starts at 1.
                m_Ptr = static_cast<T*>(ptr);
            }

            template <typename T2>
                requires detail::PtrConvertibleTo<T2, T> && detail::IntrusivelyCountable<T2>
            constexpr explicit Ref(T2* ptr) noexcept
                : m_Ptr(static_cast<T*>(ptr))
            {
                if (m_Ptr)
                    m_Ptr->AddRef();
            }

        private:
            T* m_Ptr = nullptr;

            template <typename T2>
            friend class Ref;

            template <typename T2, typename... Args>
                requires detail::NonArray<T2> && detail::IntrusivelyCountable<T2>
            friend constexpr Ref<T2> CreateRef(Args&&...);

            template <typename Wanted, typename T2>
            friend AutoRef<Wanted> detail::CastCopy(Wanted*, const intr::Ref<T2>&) noexcept;

            template <typename Wanted, typename T2>
            friend AutoRef<Wanted> detail::CastMove(Wanted*, intr::Ref<T2>&&) noexcept;
        };

        ILM_EXPORT template <typename T, typename... Args>
            requires detail::NonArray<T> && detail::IntrusivelyCountable<T>
        [[nodiscard]] constexpr Ref<T> CreateRef(Args&&... args)
        {
            return Ref<T>(detail::AdoptConstructorTag{}, new T(std::forward<Args>(args)...));
        }
    }  // namespace intr

    // A non-owning view that grants temporary direct access to reference count
    // manipulation for an existing Ref.
    //
    // This type does not participate in ownership or lifetime management. It may be
    // used to increment or decrement the underlying object's reference count when
    // higher-level ownership semantics are not suitable.
    //
    // Important notes:
    //  * The referenced object must remain valid for the entire lifetime of this
    //    instance. This class makes no guarantees about lifetime safety.
    //  * Misuse can cause leaks, premature destruction, or inconsistencies in
    //    ownership models. It should only be used when a clear manual strategy for
    //    reference handling exists.
    //  * Constructing this type is an explicit opt-in to bypassing automatic
    //    lifetime management. Only cast the magic unsafe spell if you know what you're doing!
    //
    // Use with extreme caution, for this type is dangerous...
    ILM_EXPORT template <typename T>
    class UnsafeRef : public detail::RefBase<T>
    {
    private:
        // UnsafeRef may only be created by calling ilm::UnsafeRefCast
        constexpr explicit UnsafeRef(const Ref<T>& ref) noexcept { this->UnsafelyConstructFrom(ref); }

    public:
        UnsafeRef(const UnsafeRef&)            = delete;
        UnsafeRef& operator=(const UnsafeRef&) = delete;
        UnsafeRef(UnsafeRef&&)                 = delete;
        UnsafeRef& operator=(UnsafeRef&&)      = delete;
        UnsafeRef(std::nullptr_t)              = delete;
        UnsafeRef& operator=(std::nullptr_t)   = delete;

        UnsafeRef& operator=(const Ref<T>&) = delete;
        UnsafeRef& operator=(Ref<T>&&)      = delete;

        // UnsafeRef may never be default-initialized.
        UnsafeRef()            = delete;
        constexpr ~UnsafeRef() = default;

        void IncRef() noexcept { this->IncRefImpl(); }
        void DecRef() noexcept { this->DecRefImpl(); }

        void IncWeakRef() noexcept { this->IncWeakRefImpl(); }
        void DecWeakRef() noexcept { this->DecWeakRefImpl(); }

        constexpr uint32_t RefCount() const noexcept { return this->RefCountImpl(); }
        constexpr uint32_t WeakRefCount() const noexcept { return this->WeakRefCountImpl(); }

    private:
        template <typename T2>
        friend class UnsafeRef;

        template <typename T2>
        friend constexpr UnsafeRef<T2> UnsafeRefCast(const Ref<T2>&) noexcept;
    };

    // Unsafe cast and copy
    ILM_EXPORT template <typename T>
    [[nodiscard]] constexpr UnsafeRef<T> UnsafeRefCast(const Ref<T>& ref) noexcept
    {
        return UnsafeRef<T>(ref);
    }

    // Static cast and copy
    ILM_EXPORT template <typename Wanted, detail::StronglyCounted Ptr>
    [[nodiscard]] AutoRef<Wanted> StaticRefCast(const Ptr& ref) noexcept
    {
        const auto ptr = static_cast<Wanted*>(ref.Raw());
        return detail::CastCopy<Wanted>(ptr, ref);
    }

    // Static cast and move
    ILM_EXPORT template <typename Wanted, detail::StronglyCounted Ptr>
    [[nodiscard]] AutoRef<Wanted> StaticRefCast(Ptr&& ref) noexcept
    {
        const auto ptr = static_cast<Wanted*>(ref.Raw());
        return detail::CastMove<Wanted>(ptr, std::move(ref));
    }

    // Dynamic cast and copy
    ILM_EXPORT template <typename Wanted, detail::StronglyCounted Ptr>
    [[nodiscard]] AutoRef<Wanted> DynamicRefCast(const Ptr& ref) noexcept
    {
        const auto ptr = dynamic_cast<Wanted*>(ref.Raw());
        if (!ptr)
            return nullptr;  // Failed cast: ref keeps ownership.

        return detail::CastCopy<Wanted>(ptr, ref);
    }

    // Dynamic cast and move
    ILM_EXPORT template <typename Wanted, detail::StronglyCounted Ptr>
    [[nodiscard]] AutoRef<Wanted> DynamicRefCast(Ptr&& ref) noexcept
    {
        const auto ptr = dynamic_cast<Wanted*>(ref.Raw());
        if (!ptr)
            return nullptr;  // Failed cast: ref keeps ownership.

        return detail::CastMove<Wanted>(ptr, std::move(ref));
    }

    // Reinterpret cast and copy
    ILM_EXPORT template <typename Wanted, detail::StronglyCounted Ptr>
    [[nodiscard]] AutoRef<Wanted> ReinterpretRefCast(const Ptr& ref) noexcept
    {
        const auto ptr = reinterpret_cast<Wanted*>(ref.Raw());
        return detail::CastCopy<Wanted>(ptr, ref);
    }

    // Reinterpret cast and move
    ILM_EXPORT template <typename Wanted, detail::StronglyCounted Ptr>
    [[nodiscard]] AutoRef<Wanted> ReinterpretRefCast(Ptr&& ref) noexcept
    {
        const auto ptr = reinterpret_cast<Wanted*>(ref.Raw());
        return detail::CastMove<Wanted>(ptr, std::move(ref));
    }

    // Const cast and copy
    ILM_EXPORT template <typename Wanted, detail::StronglyCounted Ptr>
    [[nodiscard]] AutoRef<Wanted> ConstRefCast(const Ptr& ref) noexcept
    {
        const auto ptr = const_cast<Wanted*>(ref.Raw());
        return detail::CastCopy<Wanted>(ptr, ref);
    }

    // Const cast and move
    ILM_EXPORT template <typename Wanted, detail::StronglyCounted Ptr>
    [[nodiscard]] AutoRef<Wanted> ConstRefCast(Ptr&& ref) noexcept
    {
        const auto ptr = const_cast<Wanted*>(ref.Raw());
        return detail::CastMove<Wanted>(ptr, std::move(ref));
    }

    ILM_EXPORT template <typename T>
    class WeakRef : public detail::RefBase<T>
    {
    public:
        constexpr WeakRef(const Ref<T>& ref) noexcept { this->WeaklyConstructFrom(ref); }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr WeakRef(const Ref<T2>& ref) noexcept
        {
            this->WeaklyConstructFrom(ref);
        }

        constexpr WeakRef& operator=(const Ref<T>& other) noexcept
        {
            WeakRef(other).Swap(*this);
            return *this;
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr WeakRef& operator=(const Ref<T2>& other) noexcept
        {
            WeakRef(other).Swap(*this);
            return *this;
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr WeakRef(const WeakRef<T2>& weakRef) noexcept
        {
            this->WeaklyConstructFrom(weakRef);
        }

        constexpr WeakRef(const WeakRef& weakRef) noexcept { this->WeaklyConstructFrom(weakRef); }

        constexpr WeakRef& operator=(const WeakRef& other) noexcept
        {
            WeakRef(other).Swap(*this);
            return *this;
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr WeakRef& operator=(const WeakRef<T2>& other) noexcept
        {
            WeakRef(other).Swap(*this);
            return *this;
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr WeakRef(WeakRef<T2>&& weakRef) noexcept
        {
            this->MoveConstructFrom(std::move(weakRef));
        }

        constexpr WeakRef(WeakRef&& weakRef) noexcept { this->MoveConstructFrom(std::move(weakRef)); }

        constexpr WeakRef& operator=(WeakRef&& other) noexcept
        {
            WeakRef(std::move(other)).Swap(*this);
            return *this;
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr WeakRef& operator=(WeakRef<T2>&& other) noexcept
        {
            WeakRef(std::move(other)).Swap(*this);
            return *this;
        }

        constexpr WeakRef(std::nullptr_t) noexcept
            : detail::RefBase<T>(nullptr)
        {
        }

        constexpr WeakRef& operator=(std::nullptr_t) noexcept
        {
            Reset();
            return *this;
        }

        constexpr WeakRef() = default;
        constexpr ~WeakRef() noexcept { this->DecWeakRefImpl(); }

        constexpr void Swap(WeakRef& other) noexcept
        {
            if (this != &other)
                this->SwapImpl(other);
        }

        constexpr void Reset() noexcept { WeakRef(nullptr).Swap(*this); }

        constexpr uint32_t RefCount() const noexcept { return this->RefCountImpl(); }

        constexpr bool Unique() const noexcept { return RefCount() == 1; }

        constexpr bool Expired() const noexcept { return RefCount() == 0; }

        [[nodiscard]] constexpr Ref<T> Lock() const noexcept { return Ref<T>(*this); }

        constexpr T* Raw() const noexcept { return this->GetRaw(); }

        constexpr explicit operator bool() const noexcept { return !Expired(); }

    private:
        template <typename T2>
        friend class WeakRef;
    };

    // Stream << Scope<T, D>
    ILM_EXPORT template <typename CharT, typename Traits, typename T, typename D>
    std::basic_ostream<CharT, Traits>& operator<<(std::basic_ostream<CharT, Traits>& ostream, const Scope<T, D>& ptr)
    {
        return ostream << static_cast<const void*>(ptr.Raw());
    }

    // Stream << Ref/intr::Ref/WeakRef
    ILM_EXPORT template <typename CharT, typename Traits, detail::RefLike PtrT>
    std::basic_ostream<CharT, Traits>& operator<<(std::basic_ostream<CharT, Traits>& ostream, const PtrT& ptr)
    {
        return ostream << static_cast<const void*>(ptr.Raw());
    }

    // Ref/intr::Ref/WeakRef <-> Ref/intr::Ref/WeakRef
    ILM_EXPORT template <detail::RefLike Lhs, detail::RefLike Rhs>
    [[nodiscard]] constexpr bool operator==(const Lhs& left, const Rhs& right) noexcept
    {
        return left.Raw() == right.Raw();
    }

    // Ref/intr::Ref/WeakRef <=> Ref/intr::Ref/WeakRef
    ILM_EXPORT template <detail::RefLike Lhs, detail::RefLike Rhs>
    [[nodiscard]] constexpr std::strong_ordering operator<=>(const Lhs& left, const Rhs& right) noexcept
    {
        return std::compare_three_way{}(left.Raw(), right.Raw());
    }

    // Ref/intr::Ref/WeakRef <-> Raw pointer
    ILM_EXPORT template <detail::RefLike Lhs, typename T>
    [[nodiscard]] constexpr bool operator==(const Lhs& left, T* right) noexcept
    {
        return left.Raw() == right;
    }

    // Ref/intr::Ref/WeakRef <=> Raw pointer
    ILM_EXPORT template <detail::RefLike Lhs, typename T>
    [[nodiscard]] constexpr std::strong_ordering operator<=>(const Lhs& left, T* right) noexcept
    {
        return std::compare_three_way{}(left.Raw(), right);
    }

    // Ref/intr::Ref/WeakRef <-> nullptr
    ILM_EXPORT template <detail::RefLike Lhs>
    [[nodiscard]] constexpr bool operator==(const Lhs& left, std::nullptr_t) noexcept
    {
        return left.Raw() == nullptr;
    }

    // Ref/intr::Ref/WeakRef <=> nullptr
    ILM_EXPORT template <detail::RefLike Lhs>
    [[nodiscard]] constexpr std::strong_ordering operator<=>(const Lhs& left, std::nullptr_t) noexcept
    {
        return std::compare_three_way{}(left.Raw(), static_cast<decltype(left.Raw())>(nullptr));
    }

    namespace intr
    {
        // Make the RefLike operators visible to ADL for intr::Ref.
        ILM_EXPORT using ilm::operator<<;
        ILM_EXPORT using ilm::operator==;
        ILM_EXPORT using ilm::operator<=>;
    }  // namespace intr
}  // namespace ilm

// std::hash specializations
namespace std
{
    template <typename T, typename D>
    struct hash<::ilm::Scope<T, D>>
    {
        size_t operator()(const ::ilm::Scope<T, D>& ptr) const noexcept { return hash<T*>{}(ptr.Raw()); }
    };

    template <ilm::detail::RefLike Ref>
    struct hash<Ref>
    {
        size_t operator()(const Ref& ptr) const noexcept { return hash<decltype(ptr.Raw())>{}(ptr.Raw()); }
    };
}  // namespace std
