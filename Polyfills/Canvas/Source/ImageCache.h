#pragma once

#include <cstdint>
#include <memory>
#include <unordered_map>

namespace Babylon::Polyfills::Internal
{
    struct CanvasImageLifetime final {};
    using CanvasImageLifetimeToken = std::shared_ptr<const CanvasImageLifetime>;

    // A context owns the GPU handles; an image owns only its lifetime token.
    // Reusing an image address and content generation cannot resurrect an old handle.
    class CanvasImageCache final
    {
    public:
        template<typename Create, typename Retire>
        int Resolve(const void* image, const CanvasImageLifetimeToken& lifetime, uint32_t generation, Create&& create, Retire&& retire)
        {
            const auto found = m_images.find(image);
            if (found != m_images.end())
            {
                if (found->second.lifetime.lock() == lifetime && found->second.generation == generation)
                {
                    return found->second.index;
                }
                const int previous = found->second.index;
                m_images.erase(found);
                retire(previous);
            }

            const int index = create();
            try
            {
                m_images.emplace(image, Entry{index, lifetime, generation});
            }
            catch (...)
            {
                retire(index);
                throw;
            }
            return index;
        }

        template<typename Retire>
        void Prune(Retire&& retire)
        {
            for (auto entry = m_images.begin(); entry != m_images.end();)
            {
                if (!entry->second.lifetime.expired())
                {
                    ++entry;
                    continue;
                }
                const int index = entry->second.index;
                entry = m_images.erase(entry);
                retire(index);
            }
        }

        template<typename Retire>
        void Clear(Retire&& retire)
        {
            while (!m_images.empty())
            {
                const auto entry = m_images.begin();
                const int index = entry->second.index;
                m_images.erase(entry);
                retire(index);
            }
        }

    private:
        struct Entry
        {
            int index;
            std::weak_ptr<const CanvasImageLifetime> lifetime;
            uint32_t generation;
        };
        std::unordered_map<const void*, Entry> m_images;
    };
}
