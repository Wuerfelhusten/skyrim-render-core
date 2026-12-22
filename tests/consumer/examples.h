#pragma once
#include <render/Async.h>
#include <render/Device.h>

#include <filesystem>
#include <span>

// The README shows these functions. They are compiled and run here so that it stays true.
render::Image Picture(const render::PrivateDevice& a_gpu, std::span<const render::Mesh> a_meshes);
void          Save(const render::Image& a_image, const std::filesystem::path& a_folder);
