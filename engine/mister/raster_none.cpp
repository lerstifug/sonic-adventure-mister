/* a raster that draws nothing, for the MiSTer until its own stands: a run on
 * the board then times the game, its records and its scenes, and no driver */
#include "raster.h"

namespace pc {

struct Raster::Impl {
    uint32_t textures = 0;
    std::vector<uint32_t> free;
};

Raster::~Raster()
{
    delete impl_;
}

bool Raster::open(const RasterOptions &, std::string &why)
{
    if (impl_ != nullptr) {
        why = "the raster is open";
        return false;
    }
    impl_ = new Impl();
    return true;
}

std::string Raster::device_name() const
{
    return "no device: this build draws nothing";
}

uint32_t Raster::add_texture(const Image &, std::string &)
{
    if (!impl_->free.empty()) {
        uint32_t texture = impl_->free.back();

        impl_->free.pop_back();
        return texture;
    }
    return ++impl_->textures;
}

void Raster::free_texture(uint32_t texture)
{
    impl_->free.push_back(texture);
}

float Raster::reach() const
{
    return 0.0F;
}

#ifdef SA_GL1
void Raster::indices(const std::vector<uint32_t> &)
{
}
#endif

bool Raster::submit(uint32_t, const PictureUniform &, uint32_t,
                    const std::vector<Vertex> &, const std::vector<Batch> &,
                    bool, std::string &, const std::vector<float> *)
{
    return true;
}

void Raster::wide(bool)
{
}

bool Raster::broken(std::string &) const
{
    return false;
}

bool Raster::done(uint32_t)
{
    return true;
}

void Raster::wait(uint32_t)
{
}

uint32_t Raster::lost(uint32_t)
{
    return 0;
}

uint32_t Raster::cut(uint32_t)
{
    return 0;
}

uint64_t Raster::gpu_ns(uint32_t)
{
    return 0;
}

bool Raster::read(uint32_t, void *)
{
    return false;
}

} // namespace pc
