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
// This is used by Scope & ControlBlock to remove the deleter member from its memory layout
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
import std;
#else
#    define ILM_EXPORT
#    include <atomic>
#    include <compare>
#    include <concepts>
#    include <cstdint>
#    include <functional>
#    include <memory>
#    include <ostream>
#    include <type_traits>
#    include <utility>
#endif


namespace ilm
{
    using std::uint32_t;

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

    // Contains internal implementation details.
    namespace detail
    {
        // T2 is the same class as, or is derived from, Base.
        // Deliberately identical to the old std::is_base_of_v<Base, T2> constraint
        // (NOTE: not std::derived_from, which additionally demands public, unambiguous inheritance).
        // Usage: template<detail::DerivedFrom<T> T2> means T2 must derive from T.
        template <typename T2, typename Base>
        concept DerivedFrom = std::is_base_of_v<Base, T2>;

        // Gates operator-> / operator* so that Ref<void> / Scope<void> remain usable.
        template <typename T>
        concept NonVoid = !std::same_as<T, void>;

        // Gates CreateScope / CreateRef (array types are not supported yet).
        // TODO(Adam): Add support for arrays!
        template <typename T>
        concept NonArray = !std::is_array_v<T>;

        // Base is T2 with const added. Only for non-class types such as int, because std::is_base_of is
        // always false for those so detail::DerivedFrom cannot express it (class types are covered by detail::DerivedFrom).
        // Usage: template<detail::AddsConst<T> T2> means T must be const T2
        template <typename T2, typename Base>
        concept AddsConst = !std::is_class_v<T2> && !std::is_const_v<T2> && std::same_as<std::add_const_t<T2>, Base>;

        // T2 is the same type as T (ignoring cv) or T has a virtual destructor, so deleting a T2 through a T* is well-defined.
        // This is meant to guard against UB during delete.
        template <typename T, typename T2>
        constexpr bool IsSafeToDeleteAs = std::is_same_v<std::remove_cv_t<T>, std::remove_cv_t<T2>> || std::has_virtual_destructor_v<T>;

        // Base case template for checking if a type is an instantiation of Ref/WeakRef.
        template <typename T>
        constexpr bool IsRefLike = false;

        // Ref<T> is an instantiation of Ref.
        template <typename T>
        constexpr bool IsRefLike<Ref<T>> = true;

        // WeakRef<T> is an instantiation of WeakRef which is RefLike.
        template <typename T>
        constexpr bool IsRefLike<WeakRef<T>> = true;

        // NOTE(Adam): We don't specialize this for UnsafeRef or provide comparison
        //             operator overloads as they should never be required!
        //             UnsafeRef should be hard and unappealing to use.

        // UnsafeRef<T> is an instantiation of UnsafeRef which is RefLike.
        // template <typename T>
        // constexpr inline bool IsRefLike<UnsafeRef<T>> = true;

        // T is wrapped into an instantiation of Ref, WeakRef or UnsafeRef.
        template <typename T>
        concept RefLike = IsRefLike<T>;

        // Base class for the control block used by RefLike pointers
        // TODO(Adam): Create an intrusive version of this too, and profile this one against intrusive.
        // TODO(Adam): Can we pass the DestroyObject function as a template param?
        class ControlBlockBase
        {
        public:
            virtual constexpr ~ControlBlockBase()           = default;
            virtual constexpr void DestroyObject() noexcept = 0;

            uint32_t GetStrongs() const noexcept { return m_Strongs.load(std::memory_order_acquire); }
            uint32_t GetWeaks() const noexcept { return m_Weaks.load(std::memory_order_acquire) - (GetStrongs() != 0 ? 1 : 0); }

            void IncRef() noexcept { m_Strongs.fetch_add(1, std::memory_order_relaxed); }

            // Takes a strong reference only if the object is still alive.
            bool TryIncRef() noexcept
            {
                // CAS Loop, makes WeakRef locking safe against concurrent destruction.
                // TODO(Adam): Investigate replacing this CAS loop with sticky fetch_or
                unsigned count = m_Strongs.load(std::memory_order_relaxed);
                while (count != 0)
                {
                    if (m_Strongs.compare_exchange_weak(count, count + 1, std::memory_order_acq_rel, std::memory_order_relaxed))
                        return true;
                }

                return false;
            }

            void DecRef() noexcept
            {
                if (m_Strongs.fetch_sub(1, std::memory_order_acq_rel) == 1)
                {
                    DestroyObject();
                    DecWeakRef();
                }
            }

            void IncWeakRef() noexcept { m_Weaks.fetch_add(1, std::memory_order_relaxed); }

            void DecWeakRef() noexcept
            {
                if (m_Weaks.fetch_sub(1, std::memory_order_acq_rel) == 1)
                    delete this;
            }

        private:
            std::atomic_uint m_Strongs = 1;
            std::atomic_uint m_Weaks   = 1;
        };

        // Control block: the reference counts, plus the deleter.
        // All strong owners collectively hold one weak count, so only one thread can delete the block.
        template <typename T, typename D /* = DefaultDelete<T>*/>
        class ControlBlock final : public ControlBlockBase
        {
        public:
            constexpr ControlBlock(T* ptr, D deleter) noexcept
                : m_Ptr(ptr), m_Deleter(std::move(deleter))
            {
            }

            ControlBlock(const ControlBlock&)            = delete;
            ControlBlock& operator=(const ControlBlock&) = delete;

            ControlBlock(ControlBlock&&)            = delete;
            ControlBlock& operator=(ControlBlock&&) = delete;

            virtual constexpr void DestroyObject() noexcept override { m_Deleter(m_Ptr); }

        private:
            T* m_Ptr;
            ILM_NO_UNIQUE_ADDRESS D m_Deleter{};
        };

        // Base class for Ref, UnsafeRef and WeakRef
        // std::remove_extent<> will need to be used in future to support array types.
        template <typename T>
        class RefBase
        {
        protected:
            constexpr RefBase(std::nullptr_t) noexcept
                : m_Ptr(nullptr), m_RefCount(nullptr) { };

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
                std::swap(m_RefCount, other.m_RefCount);
            }

            constexpr uint32_t RefCountImpl() const noexcept { return m_RefCount ? m_RefCount->GetStrongs() : 0; }

            constexpr uint32_t WeakRefCountImpl() const noexcept { return m_RefCount ? m_RefCount->GetWeaks() : 0; }

            constexpr void IncRefImpl() noexcept
            {
                if (m_RefCount)
                    m_RefCount->IncRef();
            }

            constexpr void DecRefImpl() noexcept
            {
                if (m_RefCount)
                    m_RefCount->DecRef();
            }

            constexpr void IncWeakRefImpl() noexcept
            {
                if (m_RefCount)
                    m_RefCount->IncWeakRef();
            }

            constexpr void DecWeakRefImpl() noexcept
            {
                if (m_RefCount)
                    m_RefCount->DecWeakRef();
            }

            template <typename T2, typename D>
            constexpr void ConstructFromRaw(T2* ptr, D deleter)
            {
                m_Ptr      = static_cast<T*>(ptr);
                m_RefCount = nullptr;

                if (!ptr)
                    return;

                try
                {
                    m_RefCount = new ControlBlock<T2, D>(ptr, std::move(deleter));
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
                m_Ptr      = static_cast<T*>(ptr);
                m_RefCount = ref.m_RefCount;

                // Guard against incrementing if we alias-constructed from an empty ref
                if (m_RefCount)
                    IncRefImpl();
            }

            template <typename T2, typename T3>
            constexpr void MoveAliasConstructFrom(T2* ptr, Ref<T3>&& ref) noexcept
            {
                m_Ptr      = static_cast<T*>(ptr);
                m_RefCount = ref.m_RefCount;

                ref.m_Ptr      = nullptr;
                ref.m_RefCount = nullptr;
            }

            template <typename T2>
            constexpr void MoveConstructFrom(RefBase<T2>&& ptr) noexcept
            {
                m_Ptr      = static_cast<T*>(ptr.m_Ptr);
                m_RefCount = ptr.m_RefCount;

                ptr.m_Ptr      = nullptr;
                ptr.m_RefCount = nullptr;
            }

            template <typename T2>
            constexpr void CopyConstructFrom(const Ref<T2>& ref) noexcept
            {
                m_Ptr      = static_cast<T*>(ref.m_Ptr);
                m_RefCount = ref.m_RefCount;

                IncRefImpl();
            }

            template <typename T2>
            constexpr void WeaklyConstructFrom(const RefBase<T2>& ptr) noexcept
            {
                m_Ptr      = static_cast<T*>(ptr.m_Ptr);
                m_RefCount = ptr.m_RefCount;

                IncWeakRefImpl();
            }

            template <typename T2>
            constexpr void ConstructFromWeak(const WeakRef<T2>& weak) noexcept
            {
                // We cannot create a strong reference to the resource if it was already deleted
                if (!weak.m_RefCount || !weak.m_RefCount->TryIncRef())
                {
                    m_Ptr      = nullptr;
                    m_RefCount = nullptr;
                    return;
                }

                m_Ptr      = static_cast<T*>(weak.m_Ptr);
                m_RefCount = weak.m_RefCount;
            }

            template <typename T2>
            constexpr void UnsafelyConstructFrom(const RefBase<T2>& ptr) noexcept
            {
                m_Ptr      = static_cast<T*>(ptr.m_Ptr);
                m_RefCount = ptr.m_RefCount;
            }

        private:
            T* m_Ptr                     = nullptr;
            ControlBlockBase* m_RefCount = nullptr;

        private:
            template <typename T2>
            friend class RefBase;

            friend class Ref<T>;
            friend class WeakRef<T>;
        };
    }  // namespace detail

    ILM_EXPORT template <typename T>
    struct DefaultDelete
    {
        constexpr DefaultDelete() noexcept = default;

        // DefaultDelete<Derived> converts to DefaultDelete<Base>, but only if that is safe.
        template <detail::DerivedFrom<T> T2>
        constexpr DefaultDelete(const DefaultDelete<T2>&) noexcept
        {
            static_assert(detail::IsSafeToDeleteAs<T, T2>, "Deleting a derived type through a base requires a virtual destructor!");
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

        template <detail::DerivedFrom<T> T2>
        constexpr explicit Scope(T2* ptr) noexcept
            : m_Ptr(ptr)
        {
            AssertSafeDelete<T2>();
        }

        template <detail::DerivedFrom<T> T2, typename D2>
            requires std::is_constructible_v<D, D2&&>
        constexpr Scope(Scope<T2, D2>&& scope) noexcept
            : m_Ptr(scope.Release()), m_Deleter(std::move(scope.m_Deleter))
        {
        }

        template <detail::DerivedFrom<T> T2, typename D2>
            requires std::is_assignable_v<D&, D2&&>
        constexpr Scope& operator=(Scope<T2, D2>&& scope) noexcept
        {
            Reset(scope.Release());
            m_Deleter = std::move(scope.m_Deleter);
            return *this;
        }

        constexpr Scope(Scope&& scope) noexcept
            : m_Ptr(scope.Release()), m_Deleter(std::move(scope.m_Deleter)) { };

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

        template <detail::DerivedFrom<T> T2>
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
                static_assert(detail::IsSafeToDeleteAs<T, T2>, "Scope<Base> can only own a derived type if Base has a virtual destructor!");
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
    Scope<T> CreateScope(Args&&... args)
    {
        return Scope<T>(new T(std::forward<Args>(args)...));
    }

    ILM_EXPORT template <typename Wanted, typename T>
    [[nodiscard]] Wanted* GetScopeBaseTypePtr(const Scope<T>& scope) noexcept
    {
        return static_cast<Wanted*>(scope.Raw());
    }

    ILM_EXPORT template <typename T>
    class Ref : public detail::RefBase<T>
    {
    public:
        constexpr explicit Ref(T* ptr) { this->ConstructFromRaw(ptr); }

        template <detail::DerivedFrom<T> T2>
        constexpr explicit Ref(T2* ptr)
        {
            this->ConstructFromRaw(ptr);
        }

        template <detail::DerivedFrom<T> T2>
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

        template <detail::DerivedFrom<T> T2>
        constexpr Ref(const Ref<T2>& ref) noexcept
        {
            this->CopyConstructFrom(ref);
        }

        template <detail::AddsConst<T> T2>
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

        template <detail::DerivedFrom<T> T2>
        constexpr Ref& operator=(const Ref<T2>& other) noexcept
        {
            Ref(other).Swap(*this);
            return *this;
        }

        template <detail::AddsConst<T> T2>
        constexpr Ref& operator=(const Ref<T2>& other) noexcept
        {
            Ref(other).Swap(*this);
            return *this;
        }

        template <detail::DerivedFrom<T> T2>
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

        template <detail::DerivedFrom<T> T2>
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

        constexpr void Reset(T* newPtr) noexcept { Ref(newPtr).Swap(*this); }

        template <detail::DerivedFrom<T> T2>
        constexpr void Reset(T2* newPtr) noexcept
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
        template <typename T2>
        friend class Ref;
    };

    ILM_EXPORT template <detail::NonArray T, typename... Args>
    [[nodiscard("Discarding a Ref leaks the resource!")]]
    Ref<T> CreateRef(Args&&... args)
    {
        return Ref<T>(new T(std::forward<Args>(args)...));
    }

    ILM_EXPORT template <typename Wanted, typename T>
    [[nodiscard]] Wanted* GetRefBaseTypePtr(const Ref<T>& ref) noexcept
    {
        return static_cast<Wanted*>(ref.Raw());
    }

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
    public:
        constexpr UnsafeRef(const Ref<T>& ref) noexcept { this->UnsafelyConstructFrom(ref); }

        template <detail::DerivedFrom<T> T2>
        constexpr UnsafeRef(const Ref<T2>& ref) noexcept
        {
            this->UnsafelyConstructFrom(ref);
        }

        constexpr UnsafeRef(std::nullptr_t) noexcept
            : detail::RefBase<T>(nullptr) { };

        constexpr UnsafeRef()  = default;
        constexpr ~UnsafeRef() = default;

        constexpr void Swap(UnsafeRef<T>& other) noexcept
        {
            if (this != &other)
                this->SwapImpl(other);
        }

        void IncRef() noexcept { this->IncRefImpl(); }
        void DecRef() noexcept { this->DecRefImpl(); }

        void IncWeakRef() noexcept { this->IncWeakRefImpl(); }
        void DecWeakRef() noexcept { this->DecWeakRefImpl(); }

        constexpr uint32_t RefCount() const noexcept { return this->RefCountImpl(); }

        constexpr uint32_t WeakRefCount() const noexcept { return this->WeakRefCountImpl(); }

        constexpr bool Valid() const noexcept { return this->Raw() != nullptr; }

        constexpr explicit operator bool() const noexcept { return Valid(); }

        constexpr UnsafeRef<T>& operator=(std::nullptr_t) noexcept
        {
            UnsafeRef<T>(nullptr).Swap(*this);
            return *this;
        }

        // NOTE: To prevent accidental usages, we intentionally deleted the Ref assignment operator overloads.
        constexpr UnsafeRef<T>& operator=(const Ref<T>&) = delete;
        constexpr UnsafeRef<T>& operator=(Ref<T>&&)      = delete;

    private:
        template <typename T2>
        friend class UnsafeRef;
    };

    // Unsafe cast and copy
    ILM_EXPORT template <typename T>
    [[nodiscard]] UnsafeRef<T> UnsafeRefCast(const Ref<T>& ref) noexcept
    {
        return UnsafeRef<T>(ref);
    }

    // Static cast and copy
    ILM_EXPORT template <typename Wanted, typename T>
    [[nodiscard]] Ref<Wanted> StaticRefCast(const Ref<T>& ref) noexcept
    {
        const auto ptr = static_cast<Wanted*>(ref.Raw());
        return Ref<Wanted>(ptr, ref);
    }

    // Static cast and move
    ILM_EXPORT template <typename Wanted, typename T>
    [[nodiscard]] Ref<Wanted> StaticRefCast(Ref<T>&& ref) noexcept
    {
        const auto ptr = static_cast<Wanted*>(ref.Raw());
        return Ref<Wanted>(ptr, std::move(ref));
    }

    // Dynamic cast and copy
    ILM_EXPORT template <typename Wanted, typename T>
    [[nodiscard]] Ref<Wanted> DynamicRefCast(const Ref<T>& ref) noexcept
    {
        const auto ptr = dynamic_cast<Wanted*>(ref.Raw());
        return Ref<Wanted>(ptr, ref);
    }

    // Dynamic cast and move
    ILM_EXPORT template <typename Wanted, typename T>
    [[nodiscard]] Ref<Wanted> DynamicRefCast(Ref<T>&& ref) noexcept
    {
        const auto ptr = dynamic_cast<Wanted*>(ref.Raw());
        if (!ptr)
            return nullptr;  // Failed cast: ref keeps ownership

        return Ref<Wanted>(ptr, std::move(ref));
    }

    // Reinterpret cast and copy
    ILM_EXPORT template <typename Wanted, typename T>
    [[nodiscard]] Ref<Wanted> ReinterpretRefCast(const Ref<T>& ref) noexcept
    {
        const auto ptr = reinterpret_cast<Wanted*>(ref.Raw());
        return Ref<Wanted>(ptr, ref);
    }

    // Reinterpret cast and move
    ILM_EXPORT template <typename Wanted, typename T>
    [[nodiscard]] Ref<Wanted> ReinterpretRefCast(Ref<T>&& ref) noexcept
    {
        const auto ptr = reinterpret_cast<Wanted*>(ref.Raw());
        return Ref<Wanted>(ptr, std::move(ref));
    }

    // Const cast and copy
    ILM_EXPORT template <typename Wanted, typename T>
    [[nodiscard]] Ref<Wanted> ConstRefCast(const Ref<T>& ref) noexcept
    {
        const auto ptr = const_cast<Wanted*>(ref.Raw());
        return Ref<Wanted>(ptr, ref);
    }

    // Const cast and move
    ILM_EXPORT template <typename Wanted, typename T>
    [[nodiscard]] Ref<Wanted> ConstRefCast(Ref<T>&& ref) noexcept
    {
        const auto ptr = const_cast<Wanted*>(ref.Raw());
        return Ref<Wanted>(ptr, std::move(ref));
    }

    ILM_EXPORT template <typename T>
    class WeakRef : public detail::RefBase<T>
    {
    public:
        constexpr WeakRef(const Ref<T>& ref) noexcept { this->WeaklyConstructFrom(ref); }

        template <detail::DerivedFrom<T> T2>
        constexpr WeakRef(const Ref<T2>& ref) noexcept
        {
            this->WeaklyConstructFrom(ref);
        }

        constexpr WeakRef& operator=(const Ref<T>& other) noexcept
        {
            WeakRef(other).Swap(*this);
            return *this;
        }

        template <detail::DerivedFrom<T> T2>
        constexpr WeakRef& operator=(const Ref<T2>& other) noexcept
        {
            WeakRef(other).Swap(*this);
            return *this;
        }

        template <detail::DerivedFrom<T> T2>
        constexpr WeakRef(const WeakRef<T2>& weakRef) noexcept
        {
            this->WeaklyConstructFrom(weakRef);
        }

        template <detail::AddsConst<T> T2>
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

        template <detail::DerivedFrom<T> T2>
        constexpr WeakRef& operator=(const WeakRef<T2>& other) noexcept
        {
            WeakRef(other).Swap(*this);
            return *this;
        }

        template <detail::AddsConst<T> T2>
        constexpr WeakRef& operator=(const WeakRef<T2>& other) noexcept
        {
            WeakRef(other).Swap(*this);
            return *this;
        }

        template <detail::DerivedFrom<T> T2>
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

        template <detail::DerivedFrom<T> T2>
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
    ILM_EXPORT template <typename _Elem, typename _Traits, typename T>
    std::basic_ostream<_Elem, _Traits>& operator<<(std::basic_ostream<_Elem, _Traits>& ostream, const Scope<T>& ptr)
    {
        return ostream << ptr.Raw();
    }

    // Stream << Ref<T>
    ILM_EXPORT template <typename _Elem, typename _Traits, typename T>
    std::basic_ostream<_Elem, _Traits>& operator<<(std::basic_ostream<_Elem, _Traits>& ostream, const Ref<T>& ptr)
    {
        return ostream << ptr.Raw();
    }

    // Stream << WeakRef<T>
    ILM_EXPORT template <typename _Elem, typename _Traits, typename T>
    std::basic_ostream<_Elem, _Traits>& operator<<(std::basic_ostream<_Elem, _Traits>& ostream, const WeakRef<T>& ptr)
    {
        return ostream << ptr.Raw();
    }

    // Ref/WeakRef <-> Ref/WeakRef
    ILM_EXPORT template <detail::RefLike Lhs, detail::RefLike Rhs>
    [[nodiscard]] constexpr bool operator==(const Lhs& left, const Rhs& right) noexcept
    {
        return left.Raw() == right.Raw();
    }

    // Ref/WeakRef <=> Ref/WeakRef
    ILM_EXPORT template <detail::RefLike Lhs, detail::RefLike Rhs>
    [[nodiscard]] constexpr std::strong_ordering operator<=>(const Lhs& left, const Rhs& right) noexcept
    {
        return std::compare_three_way{}(left.Raw(), right.Raw());
    }

    // Ref/WeakRef <-> Raw pointer
    ILM_EXPORT template <detail::RefLike Lhs, typename T>
    [[nodiscard]] constexpr bool operator==(const Lhs& left, T* right) noexcept
    {
        return left.Raw() == right;
    }

    // Ref/WeakRef <=> Raw pointer
    ILM_EXPORT template <detail::RefLike Lhs, typename T>
    [[nodiscard]] constexpr std::strong_ordering operator<=>(const Lhs& left, T* right) noexcept
    {
        return std::compare_three_way{}(left.Raw(), right);
    }

    // Ref/WeakRef <-> nullptr
    ILM_EXPORT template <detail::RefLike Lhs>
    [[nodiscard]] constexpr bool operator==(const Lhs& left, std::nullptr_t) noexcept
    {
        return left.Raw() == nullptr;
    }

    // Ref/WeakRef <=> nullptr
    ILM_EXPORT template <detail::RefLike Lhs>
    [[nodiscard]] constexpr std::strong_ordering operator<=>(const Lhs& left, std::nullptr_t) noexcept
    {
        return std::compare_three_way{}(left.Raw(), static_cast<decltype(left.Raw())>(nullptr));
    }
}  // namespace ilm

// std::hash specializations
namespace std
{
    template <typename T>
    struct hash<::ilm::Scope<T>>
    {
        size_t operator()(const ::ilm::Scope<T>& ptr) const noexcept { return hash<T*>{}(ptr.Raw()); }
    };

    template <typename T>
    struct hash<::ilm::Ref<T>>
    {
        size_t operator()(const ::ilm::Ref<T>& ptr) const noexcept { return hash<T*>{}(ptr.Raw()); }
    };

    template <typename T>
    struct hash<::ilm::WeakRef<T>>
    {
        size_t operator()(const ::ilm::WeakRef<T>& ptr) const noexcept { return hash<T*>{}(ptr.Raw()); }
    };
}  // namespace std
