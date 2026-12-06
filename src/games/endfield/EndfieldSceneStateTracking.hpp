/*
 * Copyright (C) 2022 Patrick Mours
 * SPDX-License-Identifier: BSD-3-Clause OR MIT
 */

#pragma once

#include <reshade.hpp>
#include <vector>
#include <unordered_map>

/// <summary>
/// A state block capturing current state of a command list.
/// </summary>
struct endfield_scene_state_block
{
	/// <summary>
	/// Binds all state captured by this state block on the specified command list.
	/// </summary>
	/// <param name="cmd_list">Target command list to bind the state on.</param>
	void apply(reshade::api::command_list *cmd_list) const;

	/// <summary>
	/// Removes all state in this state block.
	/// </summary>
	void clear();

	std::vector<reshade::api::resource_view> render_targets;
	reshade::api::resource_view depth_stencil = { 0 };
	std::unordered_map<reshade::api::pipeline_stage, reshade::api::pipeline> pipelines;
	reshade::api::primitive_topology primitive_topology = reshade::api::primitive_topology::undefined;
	uint32_t blend_constant = 0;
	uint32_t sample_mask = 0xFFFFFFFF;
	uint32_t front_stencil_reference_value = 0;
	uint32_t back_stencil_reference_value = 0;
	std::vector<reshade::api::viewport> viewports;
	std::vector<reshade::api::rect> scissor_rects;
	std::unordered_map<reshade::api::shader_stage, std::pair<reshade::api::pipeline_layout, std::vector<reshade::api::descriptor_table>>> descriptor_tables;
	reshade::api::resource index_buffer = { 0 };
	uint64_t index_offset = 0;
	uint32_t index_size = 0;
	struct vertex_buffer_binding
	{
		reshade::api::resource buffer = { 0 };
		uint64_t offset = 0;
		uint32_t stride = 0;
	};
	std::vector<vertex_buffer_binding> vertex_buffers;
};

/// <summary>
/// An instance of this is automatically created for all command lists and can be queried with <c>cmd_list->get_private_data&lt;endfield_scene_state_tracking&gt;()</c> (assuming state tracking was registered via <see cref="endfield_scene_state_tracking::register_events"/>).
/// </summary>
class __declspec(uuid("fa15a0f8-1c4e-4c8d-9fbb-a8702efebdbc")) endfield_scene_state_tracking : public endfield_scene_state_block
{
public:
	/// <summary>
	/// Registers all the necessary add-on events for state tracking to work.
	/// </summary>
	static void register_events();
	/// <summary>
	/// Unregisters all the necessary add-on events for state tracking to work.
	/// </summary>
	static void unregister_events();
};

endfield_scene_state_tracking *get_endfield_scene_state_tracking(reshade::api::command_list *cmd_list);
