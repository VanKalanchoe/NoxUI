#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <type_traits>
#include <utility>

namespace NoxUI
{
    class RefCounted;

    namespace Detail
    {
        struct WeakControlBlock
        {
            std::atomic<uint32_t> WeakRefs{ 1 }; // +1 held by RefCounted while alive
            RefCounted* Object = nullptr;
            std::mutex Mutex;

            void IncWeak() { WeakRefs.fetch_add(1, std::memory_order_relaxed); }
            void DecWeak()
            {
                if (WeakRefs.fetch_sub(1, std::memory_order_acq_rel) == 1)
                    delete this;
            }
        };
    }

    class RefCounted
    {
    public:
        void IncRefCount() const { m_RefCount.fetch_add(1, std::memory_order_relaxed); }
        bool TryIncRefCount() const
        {
            uint32_t count = m_RefCount.load(std::memory_order_acquire);
            while (count > 0)
            {
                if (m_RefCount.compare_exchange_weak(count, count + 1, std::memory_order_acq_rel, std::memory_order_acquire))
                    return true;
            }
            return false;
        }
        void DecRefCount() const
        {
            if (m_RefCount.fetch_sub(1, std::memory_order_acq_rel) == 1)
            {
                if (Detail::WeakControlBlock* block = m_WeakBlock.load(std::memory_order_acquire))
                {
                    {
                        std::lock_guard<std::mutex> lock(block->Mutex);
                        block->Object = nullptr;
                    }
                    block->DecWeak();
                }
                delete this;
            }
        }

        uint32_t GetRefCount() const { return m_RefCount.load(std::memory_order_acquire); }

        Detail::WeakControlBlock* GetOrCreateWeakBlock() const
        {
            Detail::WeakControlBlock* block = m_WeakBlock.load(std::memory_order_acquire);
            if (!block)
            {
                auto* fresh = new Detail::WeakControlBlock();
                fresh->Object = const_cast<RefCounted*>(this);
                if (!m_WeakBlock.compare_exchange_strong(block, fresh, std::memory_order_acq_rel, std::memory_order_acquire))
                    delete fresh;
                else
                    block = fresh;
            }
            return block;
        }

    protected:
        RefCounted() = default;
        virtual ~RefCounted() = default;

    private:
        mutable std::atomic<uint32_t> m_RefCount = 0;
        mutable std::atomic<Detail::WeakControlBlock*> m_WeakBlock = nullptr;
    };

    template <typename T>
    class Ref
    {
    public:
        struct AdoptTag {};

        Ref() = default;
        Ref(std::nullptr_t) : m_Ptr(nullptr) {}
        explicit Ref(T* ptr) : m_Ptr(ptr) { if (m_Ptr) m_Ptr->IncRefCount(); }
        Ref(T* ptr, AdoptTag) : m_Ptr(ptr) {}
        Ref(const Ref& other) : m_Ptr(other.m_Ptr) { if (m_Ptr) m_Ptr->IncRefCount(); }
        Ref(Ref&& other) noexcept : m_Ptr(other.m_Ptr) { other.m_Ptr = nullptr; }

        ~Ref() { if (m_Ptr) m_Ptr->DecRefCount(); }

        Ref& operator=(const Ref& other)
        {
            if (m_Ptr != other.m_Ptr)
            {
                T* old = m_Ptr;
                m_Ptr = other.m_Ptr;
                if (m_Ptr) m_Ptr->IncRefCount();
                if (old) old->DecRefCount();
            }
            return *this;
        }

        Ref& operator=(Ref&& other) noexcept
        {
            if (this != &other)
            {
                T* old = m_Ptr;
                m_Ptr = other.m_Ptr;
                other.m_Ptr = nullptr;
                if (old) old->DecRefCount();
            }
            return *this;
        }

        Ref& operator=(std::nullptr_t)
        {
            T* old = m_Ptr;
            m_Ptr = nullptr;
            if (old) old->DecRefCount();
            return *this;
        }

        template <typename U, typename = std::enable_if_t<std::is_convertible_v<U*, T*>>>
        Ref(const Ref<U>& other)
        {
            m_Ptr = other.get();
            if (m_Ptr)
                m_Ptr->IncRefCount();
        }

        template <typename U, typename = std::enable_if_t<std::is_convertible_v<U*, T*>>>
        Ref(Ref<U>&& other) noexcept
        {
            m_Ptr = other.release();
        }

        T* get() const { return m_Ptr; }
        T& operator*() const { return *m_Ptr; }
        T* operator->() const { return m_Ptr; }
        explicit operator bool() const { return m_Ptr != nullptr; }

        T* release() noexcept
        {
            T* ptr = m_Ptr;
            m_Ptr = nullptr;
            return ptr;
        }

        void reset(T* ptr = nullptr)
        {
            if (m_Ptr != ptr)
            {
                T* old = m_Ptr;
                m_Ptr = ptr;
                if (m_Ptr) m_Ptr->IncRefCount();
                if (old) old->DecRefCount();
            }
        }

        bool operator==(const Ref& other) const { return m_Ptr == other.m_Ptr; }
        bool operator!=(const Ref& other) const { return m_Ptr != other.m_Ptr; }
        bool operator==(std::nullptr_t) const { return m_Ptr == nullptr; }
        bool operator!=(std::nullptr_t) const { return m_Ptr != nullptr; }

    private:
        T* m_Ptr = nullptr;
    };

    template <typename T>
    class WeakRef
    {
    public:
        WeakRef() = default;
        WeakRef(std::nullptr_t) : m_Block(nullptr) {}
        WeakRef(const Ref<T>& ref) { Bind(ref.get()); }
        explicit WeakRef(T* ptr) { Bind(ptr); }

        WeakRef(const WeakRef& other) : m_Block(other.m_Block)
        {
            if (m_Block) m_Block->IncWeak();
        }
        WeakRef(WeakRef&& other) noexcept : m_Block(other.m_Block)
        {
            other.m_Block = nullptr;
        }
        template <typename U, typename = std::enable_if_t<std::is_convertible_v<U*, T*>>>
        WeakRef(const Ref<U>& ref) { Bind(ref.get()); }

        ~WeakRef() { Reset(); }

        WeakRef& operator=(const WeakRef& other)
        {
            if (m_Block != other.m_Block)
            {
                Detail::WeakControlBlock* old = m_Block;
                m_Block = other.m_Block;
                if (m_Block) m_Block->IncWeak();
                if (old) old->DecWeak();
            }
            return *this;
        }

        WeakRef& operator=(WeakRef&& other) noexcept
        {
            if (this != &other)
            {
                Detail::WeakControlBlock* old = m_Block;
                m_Block = other.m_Block;
                other.m_Block = nullptr;
                if (old) old->DecWeak();
            }
            return *this;
        }

        WeakRef& operator=(const Ref<T>& ref)
        {
            Reset();
            Bind(ref.get());
            return *this;
        }

        WeakRef& operator=(std::nullptr_t)
        {
            Reset();
            return *this;
        }

        void Reset()
        {
            if (m_Block)
            {
                Detail::WeakControlBlock* old = m_Block;
                m_Block = nullptr;
                old->DecWeak();
            }
        }

        Ref<T> Lock() const
        {
            if (!m_Block)
                return nullptr;
            std::lock_guard<std::mutex> lock(m_Block->Mutex);
            if (!m_Block->Object || !m_Block->Object->TryIncRefCount())
                return nullptr;
            return Ref<T>(static_cast<T*>(m_Block->Object), typename Ref<T>::AdoptTag{});
        }

        bool Expired() const
        {
            if (!m_Block)
                return true;
            std::lock_guard<std::mutex> lock(m_Block->Mutex);
            return m_Block->Object == nullptr || m_Block->Object->GetRefCount() == 0;
        }

    private:
        void Bind(T* ptr)
        {
            if (ptr)
            {
                m_Block = ptr->GetOrCreateWeakBlock();
                m_Block->IncWeak();
            }
        }

        Detail::WeakControlBlock* m_Block = nullptr;
    };

    template <typename T, typename U>
    Ref<T> RefCast(const Ref<U>& other)
    {
        return Ref<T>(dynamic_cast<T*>(other.get()));
    }

    template <typename T, typename... Args>
    Ref<T> CreateRef(Args&&... args)
    {
        return Ref<T>(new T(std::forward<Args>(args)...));
    }

    template <typename T, typename... Args>
    Ref<T> MakeRef(Args&&... args)
    {
        return Ref<T>(new T(std::forward<Args>(args)...));
    }
}
