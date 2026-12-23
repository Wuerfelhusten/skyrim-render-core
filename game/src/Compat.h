#pragma once
// The two CommonLib families name the same memory differently. alandtse's CommonLibVR (NG) builds
// one DLL for several runtimes and reaches most members through functions; powerof3's CommonLibSSE
// builds for one runtime and has them in the object. Everything that differs goes through here.
//
// Each function asks the type what it offers, so there is no switch to set. They create nothing
// with a destructor, so a guarded read (Guard.h) may call them.

// Include after RE/Skyrim.h, which refuses to come after Windows.
#include <Windows.h>

#include <cstdint>

namespace render::game::compat
{
	// alphaProperty, shaderProperty, skinInstance, rendererData, vertexDesc
	template <class Geometry>
	[[nodiscard]] auto& GeometryData(Geometry* a_geometry)
	{
		if constexpr (requires { a_geometry->GetGeometryRuntimeData(); }) {
			return a_geometry->GetGeometryRuntimeData();
		} else {
			return *a_geometry;
		}
	}

	// triangleCount, vertexCount
	template <class Shape>
	[[nodiscard]] auto& ShapeData(Shape* a_shape)
	{
		if constexpr (requires { a_shape->GetTrishapeRuntimeData(); }) {
			return a_shape->GetTrishapeRuntimeData();
		} else {
			return *a_shape;
		}
	}

	// dynamicData, lock, dataSize
	template <class Shape>
	[[nodiscard]] auto& DynamicData(Shape* a_shape)
	{
		if constexpr (requires { a_shape->GetDynamicTrishapeRuntimeData(); }) {
			return a_shape->GetDynamicTrishapeRuntimeData();
		} else {
			return *a_shape;
		}
	}

	// numPartitions, partitions
	template <class Skin>
	[[nodiscard]] auto& DismemberData(Skin* a_skin)
	{
		if constexpr (requires { a_skin->GetRuntimeData(); }) {
			return a_skin->GetRuntimeData();
		} else {
			return *a_skin;
		}
	}

	template <class Partition>
	[[nodiscard]] bool Visible(const Partition& a_partition)
	{
		if constexpr (requires { a_partition.editorVisible; }) {
			return a_partition.editorVisible;
		} else {
			return a_partition.visible;
		}
	}

	template <class Node>
	[[nodiscard]] auto& Children(Node* a_node)
	{
		if constexpr (requires { a_node->GetChildren(); }) {
			return a_node->GetChildren();
		} else {
			return a_node->children;
		}
	}

	template <class SkinData>
	[[nodiscard]] std::uint32_t BoneCount(SkinData* a_data)
	{
		if constexpr (requires { a_data->GetBoneCount(); }) {
			return a_data->GetBoneCount();
		} else {
			return a_data->bones;
		}
	}

	template <class SkinData>
	[[nodiscard]] const auto& SkinToBone(SkinData* a_data, std::uint32_t a_bone)
	{
		if constexpr (requires { a_data->GetBoneDataSkinToBone(a_bone); }) {
			return a_data->GetBoneDataSkinToBone(a_bone);
		} else {
			return a_data->boneData[a_bone].skinToBone;
		}
	}

	// Null on VR, whose skins have none.
	template <class Skin>
	[[nodiscard]] CRITICAL_SECTION* SkinLock(Skin* a_skin)
	{
#ifdef SKYRIM_REL_VR  // NG only
		if constexpr (!requires { a_skin->lock; }) {
			// A build that includes VR doesn't name it. At 0x60 on SE and AE.
			return REL::Module::IsVR() ? nullptr : &REL::RelocateMember<CRITICAL_SECTION>(a_skin, 0x60);
		} else
#endif
		{
			return reinterpret_cast<CRITICAL_SECTION*>(&a_skin->lock);
		}
	}

	// forwarder, context
	template <class Renderer>
	[[nodiscard]] auto& RendererData(Renderer* a_renderer)
	{
		if constexpr (requires { a_renderer->GetRuntimeData(); }) {
			return a_renderer->GetRuntimeData();
		} else {
			return a_renderer->data;
		}
	}

	template <class Renderer>
	[[nodiscard]] CRITICAL_SECTION* RendererLock(Renderer* a_renderer)
	{
		if constexpr (requires { a_renderer->GetLock(); }) {
			return reinterpret_cast<CRITICAL_SECTION*>(&a_renderer->GetLock());
		} else {
			return reinterpret_cast<CRITICAL_SECTION*>(&a_renderer->data.lock);
		}
	}
}
