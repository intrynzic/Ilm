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

    namespace detail
    {
        struct AtomicCount;
        struct LocalCount;

        template <typename C>
        concept CountPolicy = std::same_as<C, AtomicCount> || std::same_as<C, LocalCount>;

        struct Factory;
    }  // namespace detail

    ILM_EXPORT template <typename Derived, detail::CountPolicy C>
    class IntrRefCountedBase;

    // Enables the derived class to be intrusively reference counted in a thread-safe multithreaded context.
    ILM_EXPORT template <typename Derived>
    using RefCounted = IntrRefCountedBase<Derived, detail::AtomicCount>;

    // Enables the derived class to be intrusively reference counted in a thread-local context.
    ILM_EXPORT template <typename Derived>
    using LocallyRefCounted = IntrRefCountedBase<Derived, detail::LocalCount>;

    // T statically-inherits from ilm::IntrRefCountedBase.
    ILM_EXPORT template <typename T>
    concept IntrusivelyCountable =
        requires(std::remove_const_t<T>& ref) {
            typename std::remove_const_t<T>::Type;
            ref.AddRef();
            ref.Release();
            ref.RefCount();
        } && std::derived_from<T, typename T::Type>
        && std::derived_from<T, IntrRefCountedBase<typename T::Type, typename T::CounterType>>;

    ILM_EXPORT template <typename T, detail::CountPolicy C>
    class CbStrongRef;

    ILM_EXPORT template <typename T, detail::CountPolicy C>
    class CbWeakRef;

    ILM_EXPORT template <typename T>
    class CbUnsafeRef;

    ILM_EXPORT template <typename T>
    class IntrStrongRef;

    // Thread-safe control-block Ref.
    ILM_EXPORT template <typename T>
    using Ref = CbStrongRef<T, detail::AtomicCount>;

    // Thread-safe control-block WeakRef.
    ILM_EXPORT template <typename T>
    using WeakRef = CbWeakRef<T, typename Ref<T>::CounterType>;

    // Thread-local control-block Ref.
    ILM_EXPORT template <typename T>
    using LocalRef = CbStrongRef<T, detail::LocalCount>;

    // Thread-local control-block WeakRef.
    ILM_EXPORT template <typename T>
    using LocalWeakRef = CbWeakRef<T, typename LocalRef<T>::CounterType>;

    // Unsafe view over control-block Refs.
    ILM_EXPORT template <typename T>
    using UnsafeRef = CbUnsafeRef<T>;

    // IntrusiveRef.
    ILM_EXPORT template <typename T>
    using IntrusiveRef = IntrStrongRef<T>;

    // Thread-local intrusive Ref.
    // ILM_EXPORT template <typename T>
    // using LocalIntrusiveRef = IntrStrongRef<T /*, detail::LocalCount*/>;

    // Deduces Ref or IntrusiveRef based on whether T is intrusively-countable or not.
    // ILM_EXPORT template <typename T>
    // using AutoRef = std::conditional_t<IntrusivelyCountable<T>, IntrusiveRef<T>, Ref<T>>;

    // Deduces LocalRef or LocalIntrusiveRef based on whether T is intrusively-countable or not.
    // ILM_EXPORT template <typename T>
    // using LocalAutoRef = std::conditional_t<IntrusivelyCountable<T>, LocalIntrusiveRef<T>, LocalRef<T>>;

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

        template <template <typename...> class Base>
        struct DerivedFromSpecializationOfStruct
        {
            template <typename... Args>
            static std::true_type test(const volatile Base<Args...>*);
            static std::false_type test(const volatile void*);
        };

        template <typename T, template <typename...> class Base>
        concept DerivedFromSpecializationOf = std::is_class_v<std::remove_cv_t<T>>
                                              && requires(const std::remove_cv_t<T>* p) {
                                                     {
                                                         DerivedFromSpecializationOfStruct<Base>::test(p)
                                                     } -> std::same_as<std::true_type>;
                                                 };

        template <typename T>
        concept StronglyCounted = DerivedFromSpecializationOf<T, CbStrongRef>;

        // TODO(Adam): Implement me!
        template <typename T>
        concept RefLike = true;

        struct AtomicCount
        {
            uint64_t Load(std::memory_order order) const noexcept { return Value.load(order); }
            uint64_t Add(uint64_t n, std::memory_order order) noexcept { return Value.fetch_add(n, order); }
            uint64_t Sub(uint64_t n, std::memory_order order) noexcept { return Value.fetch_sub(n, order); }

            bool IncIfNonZero(uint64_t mask, uint64_t maxRefs) noexcept
            {
                // CAS Loop, makes WeakRef locking safe against concurrent destruction.
                // TODO(Adam): Investigate replacing this CAS loop with sticky fetch_or

                const uint64_t current = Load(std::memory_order_relaxed);
                if ((current & mask) >= maxRefs) [[unlikely]]
                    std::abort();

                while ((current & mask) != 0)
                {
                    if (Value.compare_exchange_weak(
                            current,
                            current + 1,
                            std::memory_order_acq_rel,
                            std::memory_order_relaxed
                        ))
                        return true;
                }

                return false;
            }

            std::atomic<uint64_t> Value = 1;
        };

        struct LocalCount
        {
            // NOTE(Adam): While these functions can be made constexpr - they aren't,
            // this struct & LocalCount above are duck-typed, their APIs must match exactly.

            uint64_t Load(std::memory_order) const noexcept { return Value; }
            uint64_t Add(uint64_t n, std::memory_order) noexcept { return std::exchange(Value, Value + n); }
            uint64_t Sub(uint64_t n, std::memory_order) noexcept { return std::exchange(Value, Value - n); }

            bool IncIfNonZero(uint64_t mask, uint64_t maxRefs) noexcept
            {
                if ((Value & mask) == 0)
                    return false;

                if ((Value & mask) >= maxRefs) [[unlikely]]
                    std::abort();

                ++Value;
                return true;
            }

            uint64_t Value = 1;
        };

        // Base class for the control block used by RefLike pointers.
        // Strong and weak reference counts are stored in a single atomic uint64 - 32 bits each for strong & weak refs.
        //
        // TODO(Adam): Can we pass the DestroyObject function as a template param?
        template <CountPolicy C>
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
                return static_cast<uint32_t>(m_PackedCounts.Load(std::memory_order_acquire) & STRONG_MASK);
            }

            uint32_t GetWeaks() const noexcept
            {
                // Subtracts the single weak ref held by all the strong refs.
                const uint64_t packed = m_PackedCounts.Load(std::memory_order_acquire);
                return static_cast<uint32_t>((packed >> WEAK_SHIFT) - (((packed & STRONG_MASK) != 0) ? 1 : 0));
            }

            void IncRef() noexcept
            {
                // Naturally adds to the lower-32 bits.
                const uint64_t prev = m_PackedCounts.Add(1, std::memory_order_relaxed);

                // This path should never execute unless there's a bug in the client program
                // Ideally you would never surpass 2.1 billion references.
                //
                // We implement the overfow safety this way instead of using a CAS loop to
                // avoid the retry-cost.
                if ((prev & STRONG_MASK) >= MAX_REFS) [[unlikely]]
                    std::abort();
            }

            // Takes a strong reference only if the object is still alive.
            bool TryIncRef() noexcept { return m_PackedCounts.IncIfNonZero(STRONG_MASK, MAX_REFS); }

            void DecRef() noexcept
            {
                const uint64_t prev = m_PackedCounts.Sub(1, std::memory_order_acq_rel);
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
                const uint64_t prev = m_PackedCounts.Add(1ull << WEAK_SHIFT, std::memory_order_relaxed);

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
                const uint64_t packed  = m_PackedCounts.Sub(1ull << WEAK_SHIFT, std::memory_order_acq_rel);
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
            C m_PackedCounts{ (1ull << WEAK_SHIFT) | 1ull };
        };

        // This control block manages a separately allocated object and its deleter.
        // Used by ilm::Ref(T*), and typically incurs two allocations to construct.
        template <typename T, CountPolicy C, typename D /* = DefaultDelete<T> */>
        class PtrControlBlock final : public ControlBlockBase<C>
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
        template <typename T, CountPolicy C>
        class StorageControlBlock final : public ControlBlockBase<C>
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

        template <typename T>
        class IRef
        {
        public:
            constexpr explicit IRef(std::nullptr_t) noexcept
                : m_Ptr(nullptr)
            {
            }

            constexpr T* Raw() const noexcept { return m_Ptr; }

            constexpr bool Valid() const noexcept { return Raw() != nullptr; }

            constexpr explicit operator bool() const noexcept { return Valid(); }

            constexpr T* operator->() noexcept
                requires detail::NonVoid<T>
            {
                return Raw();
            }

            constexpr std::add_lvalue_reference_t<T> operator*() const noexcept
                requires detail::NonVoid<T>
            {
                return *Raw();
            }

        protected:
            T* m_Ptr = nullptr;
        };

        // This is the base template for all control-block Ref, WeakRef & UnsafeRef.
        template <typename T, CountPolicy C>
        class CbRefBase : public IRef<T>
        {
        protected:
            constexpr CbRefBase(std::nullptr_t) noexcept
                : IRef<T>(nullptr), m_Block(nullptr)
            {
            }

            constexpr CbRefBase()  = default;
            constexpr ~CbRefBase() = default;

        public:
            CbRefBase(const CbRefBase&)            = delete;
            CbRefBase& operator=(const CbRefBase&) = delete;

        protected:
            constexpr void SwapImpl(CbRefBase& other) noexcept
            {
                std::swap(this->m_Ptr, other.m_Ptr);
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
                auto* block = new StorageControlBlock<T, C>(std::forward<Args>(args)...);
                this->m_Ptr = block->GetPtr();
                m_Block     = block;
            }

            template <typename T2, typename D>
            constexpr void ConstructFromRaw(T2* ptr, D deleter)
            {
                this->m_Ptr = static_cast<T*>(ptr);
                m_Block     = nullptr;

                if (!ptr)
                    return;

                try
                {
                    m_Block = new PtrControlBlock<T2, C, D>(ptr, std::move(deleter));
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
                this->m_Ptr = static_cast<T*>(ptr);
                m_Block     = ref.m_Block;

                // Guard against incrementing if we alias-constructed from an empty ref
                if (m_Block)
                    IncRefImpl();
            }

            template <typename T2, typename T3>
            constexpr void MoveAliasConstructFrom(T2* ptr, Ref<T3>&& ref) noexcept
            {
                this->m_Ptr = static_cast<T*>(ptr);
                m_Block     = ref.m_Block;

                ref.m_Ptr   = nullptr;
                ref.m_Block = nullptr;
            }

            template <typename T2>
            constexpr void MoveConstructFrom(CbRefBase<T2, C>&& ptr) noexcept
            {
                this->m_Ptr = static_cast<T*>(ptr.m_Ptr);
                m_Block     = ptr.m_Block;

                ptr.m_Ptr   = nullptr;
                ptr.m_Block = nullptr;
            }

            template <typename T2>
            constexpr void CopyConstructFrom(const Ref<T2>& ref) noexcept
            {
                this->m_Ptr = static_cast<T*>(ref.m_Ptr);
                m_Block     = ref.m_Block;

                IncRefImpl();
            }

            template <typename T2>
            constexpr void WeaklyConstructFrom(const CbRefBase<T2, C>& ptr) noexcept
            {
                this->m_Ptr = static_cast<T*>(ptr.m_Ptr);
                m_Block     = ptr.m_Block;

                IncWeakRefImpl();
            }

            // TODO(Adam): Change these to use CbWeakRef
            template <typename T2>
            constexpr void ConstructFromWeak(const WeakRef<T2>& weak) noexcept
            {
                // We cannot create a strong reference to the resource if it was already deleted
                if (!weak.m_Block || !weak.m_Block->TryIncRef())
                {
                    this->m_Ptr = nullptr;
                    m_Block     = nullptr;
                    return;
                }

                this->m_Ptr = static_cast<T*>(weak.m_Ptr);
                m_Block     = weak.m_Block;
            }

            template <typename T2>
            constexpr void UnsafelyConstructFrom(const CbRefBase<T2, C>& ptr) noexcept
            {
                this->m_Ptr = static_cast<T*>(ptr.m_Ptr);
                m_Block     = ptr.m_Block;
            }

        private:
            ControlBlockBase<C>* m_Block = nullptr;

        private:
            template <typename T2, CountPolicy C2>
            friend class CbRefBase;

            friend class CbStrongRef<T, C>;
            friend class CbWeakRef<T, C>;
        };

        //
        // TODO: Cast helpers go here
        //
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

    // TODO: Scope goes here.
    // TODO: CreateScope & GetScopeBaseTypePtr

    template <typename T, detail::CountPolicy C>
    class CbStrongRef final : detail::CbRefBase<T, C>
    {
    public:
        using Type        = T;
        using CounterType = C;

    public:
        constexpr explicit CbStrongRef(T* ptr) { this->ConstructFromRaw(ptr); }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr explicit CbStrongRef(T2* ptr)
        {
            this->ConstructFromRaw(ptr);
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr explicit CbStrongRef(const WeakRef<T2>& weak) noexcept
        {
            this->ConstructFromWeak(weak);
        }

        constexpr explicit CbStrongRef(const WeakRef<T>& weak) noexcept { this->ConstructFromWeak(weak); }

        template <typename T2, typename T3>
        constexpr CbStrongRef(T2* newPtr, const CbStrongRef<T3, C>& owner) noexcept
        {
            this->AliasConstructFrom(newPtr, owner);
        }

        template <typename T2, typename T3>
        constexpr CbStrongRef(T2* newPtr, CbStrongRef<T3, C>&& owner) noexcept
        {
            this->MoveAliasConstructFrom(newPtr, std::move(owner));
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr CbStrongRef(const CbStrongRef<T2, C>& ref) noexcept
        {
            this->CopyConstructFrom(ref);
        }

        constexpr CbStrongRef(const CbStrongRef& ref) noexcept { this->CopyConstructFrom(ref); }

        constexpr CbStrongRef& operator=(const CbStrongRef& other) noexcept
        {
            CbStrongRef(other).Swap(*this);
            return *this;
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr CbStrongRef& operator=(const CbStrongRef<T2, C>& other) noexcept
        {
            CbStrongRef(other).Swap(*this);
            return *this;
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr CbStrongRef(CbStrongRef<T2, C>&& ref) noexcept
        {
            this->MoveConstructFrom(std::move(ref));
        }

        constexpr CbStrongRef(CbStrongRef&& ref) noexcept { this->MoveConstructFrom(std::move(ref)); }

        constexpr CbStrongRef& operator=(CbStrongRef&& other) noexcept
        {
            CbStrongRef(std::move(other)).Swap(*this);
            return *this;
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr CbStrongRef& operator=(CbStrongRef<T2, C>&& other) noexcept
        {
            CbStrongRef(std::move(other)).Swap(*this);
            return *this;
        }

        constexpr CbStrongRef(std::nullptr_t) noexcept
            : detail::CbRefBase<T, C>(nullptr)
        {
        }

        constexpr CbStrongRef& operator=(std::nullptr_t) noexcept
        {
            Reset();
            return *this;
        }

        constexpr CbStrongRef() = default;
        constexpr ~CbStrongRef() noexcept { this->DecRefImpl(); }

        constexpr void Swap(CbStrongRef& other) noexcept
        {
            if (this != &other)
                this->SwapImpl(other);
        }

        template <detail::PtrConvertibleTo<T> T2>
        constexpr void Reset(T2* newPtr)
        {
            CbStrongRef(static_cast<T*>(newPtr)).Swap(*this);
        }

        constexpr void Reset() noexcept { Reset(static_cast<T*>(nullptr)); }

        constexpr uint32_t RefCount() const noexcept { return this->RefCountImpl(); }

        constexpr bool Unique() const noexcept { return RefCount() == 1; }

    private:
        template <typename... Args>
        constexpr explicit CbStrongRef(detail::InPlaceConstructorTag, Args&&... args)
        {
            this->ConstructInPlace(std::forward<Args>(args)...);
        }

        template <typename T2, detail::CountPolicy C2>
        friend class CbStrongRef;

        friend struct detail::Factory;
    };

    template <typename T, detail::CountPolicy C>
    class CbWeakRef final : detail::CbRefBase<T, C>
    {
    public:
        using Type        = T;
        using CounterType = C;
    };

    template <typename T>
    class CbUnsafeRef
    {
    public:
        using Type = T;
    };

    // Base template that enables the derived type (CRTP) to be intrusively refcounted.
    // A class deriving from IntrRefCountedBase satisfies the `IntrusivelyCountable` concept.
    ILM_EXPORT template <typename Derived, detail::CountPolicy C>
    class IntrRefCountedBase
    {
    public:
        using Type        = Derived;
        using CounterType = C;

    public:
        // TODO(Adam): Rename to IncRef
        void AddRef() const noexcept { m_RefCount.Add(1, std::memory_order_relaxed); }

        void Release() const noexcept
        {
            if (m_RefCount.Sub(1, std::memory_order_acq_rel) == 1)
            {
                static_assert(
                    std::is_final_v<Derived> || std::has_virtual_destructor_v<Derived>,
                    "The derived class must be marked `final` or implement a virtual destructor!"
                );
                delete const_cast<Derived*>(static_cast<const Derived*>(this));
            }
        }

        uint32_t RefCount() const noexcept { return m_RefCount.Load(std::memory_order_acquire); }

    protected:
        ~IntrRefCountedBase() = default;

    private:
        constexpr IntrRefCountedBase() = default;
        friend Derived;

    private:
        mutable C m_RefCount{ 1 };
    };

    template <typename T>
    class IntrStrongRef final : public detail::IRef<T>
    {
    public:
        using Type = T;
        // using CounterType = C;

    public:
        template <typename T2>
            requires detail::PtrConvertibleTo<T2, T> && IntrusivelyCountable<T2>
        constexpr IntrStrongRef(const IntrStrongRef<T2>& ref) noexcept
            : m_Ptr(static_cast<T*>(ref.m_Ptr))
        {
            if (m_Ptr)
                m_Ptr->AddRef();
        }

        constexpr IntrStrongRef(const IntrStrongRef& ref) noexcept
            : m_Ptr(ref.m_Ptr)
        {
            if (m_Ptr)
                m_Ptr->AddRef();
        }

        constexpr IntrStrongRef& operator=(const IntrStrongRef& other) noexcept
        {
            IntrStrongRef(other).Swap(*this);
            return *this;
        }

        template <typename T2>
            requires detail::PtrConvertibleTo<T2, T> && IntrusivelyCountable<T2>
        constexpr IntrStrongRef& operator=(const IntrStrongRef<T2>& other) noexcept
        {
            IntrStrongRef(other).Swap(*this);
            return *this;
        }

        template <typename T2>
            requires detail::PtrConvertibleTo<T2, T> && IntrusivelyCountable<T2>
        constexpr IntrStrongRef(Ref<T2>&& ref) noexcept
            : m_Ptr(static_cast<T*>(ref.m_Ptr))
        {
            ref.m_Ptr = nullptr;
        }

        constexpr IntrStrongRef(Ref&& ref) noexcept
            : m_Ptr(ref.m_Ptr)
        {
            ref.m_Ptr = nullptr;
        }

        constexpr IntrStrongRef& operator=(Ref&& other) noexcept
        {
            IntrStrongRef(std::move(other)).Swap(*this);
            return *this;
        }

        template <typename T2>
            requires detail::PtrConvertibleTo<T2, T> && IntrusivelyCountable<T2>
        constexpr IntrStrongRef& operator=(IntrStrongRef<T2>&& other) noexcept
        {
            IntrStrongRef(std::move(other)).Swap(*this);
            return *this;
        }

        constexpr IntrStrongRef(std::nullptr_t) noexcept
            : m_Ptr(nullptr)
        {
        }

        constexpr IntrStrongRef& operator=(std::nullptr_t) noexcept
        {
            Reset();
            return *this;
        }

        constexpr IntrStrongRef() = default;

        constexpr ~IntrStrongRef() noexcept
        {
            static_assert(IntrusivelyCountable<T>, "T is not intrusively-countable!");
            if (m_Ptr)
                m_Ptr->Release();
        }

        constexpr void Swap(IntrStrongRef& other) noexcept
        {
            if (this != &other)
                std::swap(m_Ptr, other.m_Ptr);
        }

        constexpr void Reset() noexcept { Ref(nullptr).Swap(*this); }

        constexpr uint32_t RefCount() const noexcept { return m_Ptr ? m_Ptr->RefCount() : 0; }

        constexpr bool Unique() const noexcept { return RefCount() == 1; }

    private:
        template <typename T2>
            requires detail::PtrConvertibleTo<T2, T> && IntrusivelyCountable<T2>
        constexpr explicit IntrStrongRef(detail::AdoptConstructorTag, T2* ptr) noexcept
        {
            // The refcount starts at 1.
            m_Ptr = static_cast<T*>(ptr);
        }

        template <typename T2>
            requires detail::PtrConvertibleTo<T2, T> && IntrusivelyCountable<T2>
        constexpr explicit IntrStrongRef(T2* ptr) noexcept
            : m_Ptr(static_cast<T*>(ptr))
        {
            if (m_Ptr)
                m_Ptr->AddRef();
        }

    private:
        template <typename T2>
        friend class IntrStrongRef;

        friend struct detail::Factory;
    };

    namespace detail
    {
        // CreateRef factory.
        struct Factory
        {
            template <typename T, CountPolicy C, typename... Args>
            static constexpr CbStrongRef<T, C> ControlBlock(Args&&... args)
            {
                return CbStrongRef<T, C>(InPlaceConstructorTag{}, std::forward<Args>(args)...);
            }

            template <typename T, typename... Args>
            static constexpr IntrStrongRef<T> Intrusive(Args&&... args)
            {
                return IntrStrongRef<T>(AdoptConstructorTag{}, new T(std::forward<Args>(args)...));
            }
        };

        template <typename T>
        concept ControlBlockCreatable = NonArray<T> && !IntrusivelyCountable<T>
    }  // namespace detail

    ILM_EXPORT template <detail::ControlBlockCreatable T, typename... Args>
    [[nodiscard]] constexpr Ref<T> CreateRef(Args&&... args)
    {
        return detail::Factory::ControlBlock<T, typename Ref<T>::CounterType>(std::forward<Args>(args)...);
    }

    ILM_EXPORT template <detail::ControlBlockCreatable T, typename... Args>
    [[nodiscard]] constexpr LocalRef<T> CreateLocalRef(Args&&... args)
    {
        return detail::Factory::ControlBlock<T, typename LocalRef<T>::CounterType>(std::forward<Args>(args)...);
    }

    ILM_EXPORT template <IntrusivelyCountable T, typename... Args>
    [[nodiscard]] constexpr IntrusiveRef<T> CreateIntrusiveRef(Args&&... args)
    {
        return detail::Factory::Intrusive<T>(std::forward<Args>(args)...);
    }
}  // namespace ilm
