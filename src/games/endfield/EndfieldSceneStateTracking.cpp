/*
 * Copyright (C) 2022 Patrick Mours
 * SPDX-License-Identifier: BSD-3-Clause OR MIT
 */

#include <reshade.hpp>
#include "EndfieldSceneStateTracking.hpp"

using namespace reshade::api;

void endfield_scene_state_block::apply(command_list *cmd_list) const
{
	if (!render_targets.empty() || depth_stencil != 0)
		cmd_list->bind_render_targets_and_depth_stencil(static_cast<uint32_t>(render_targets.size()), render_targets.data(), depth_stencil);

	for (const auto &[stages, pipeline] : pipelines)
		cmd_list->bind_pipeline(stages, pipeline);

	if (primitive_topology != primitive_topology::undefined)
		cmd_list->bind_pipeline_state(dynamic_state::primitive_topology, static_cast<uint32_t>(primitive_topology));
	if (blend_constant != 0)
		cmd_list->bind_pipeline_state(dynamic_state::blend_constant, blend_constant);
	if (sample_mask != 0xFFFFFFFF)
		cmd_list->bind_pipeline_state(dynamic_state::sample_mask, sample_mask);
	if (front_stencil_reference_value != 0)
		cmd_list->bind_pipeline_state(dynamic_state::front_stencil_reference_value, front_stencil_reference_value);
	if (back_stencil_reference_value != 0)
		cmd_list->bind_pipeline_state(dynamic_state::back_stencil_reference_value, back_stencil_reference_value);

	if (!viewports.empty())
		cmd_list->bind_viewports(0, static_cast<uint32_t>(viewports.size()), viewports.data());
	if (!scissor_rects.empty())
		cmd_list->bind_scissor_rects(0, static_cast<uint32_t>(scissor_rects.size()), scissor_rects.data());

	for (const auto &[stages, descriptor_state] : descriptor_tables)
		cmd_list->bind_descriptor_tables(stages, descriptor_state.first, 0, static_cast<uint32_t>(descriptor_state.second.size()), descriptor_state.second.data());
	if (index_buffer != 0)
		cmd_list->bind_index_buffer(index_buffer, index_offset, index_size);

	if (!vertex_buffers.empty())
	{
		std::vector<reshade::api::resource> buffers;
		std::vector<uint64_t> offsets;
		std::vector<uint32_t> strides;
		buffers.reserve(vertex_buffers.size());
		offsets.reserve(vertex_buffers.size());
		strides.reserve(vertex_buffers.size());
		for (const vertex_buffer_binding &binding : vertex_buffers)
		{
			buffers.push_back(binding.buffer);
			offsets.push_back(binding.offset);
			strides.push_back(binding.stride);
		}
		cmd_list->bind_vertex_buffers(0, static_cast<uint32_t>(buffers.size()), buffers.data(), offsets.data(), strides.data());
	}
}

void endfield_scene_state_block::clear()
{
	render_targets.clear();
	depth_stencil = { 0 };
	pipelines.clear();
	primitive_topology = primitive_topology::undefined;
	blend_constant = 0;
	sample_mask = 0xFFFFFFFF;
	front_stencil_reference_value = 0;
	back_stencil_reference_value = 0;
	viewports.clear();
	scissor_rects.clear();
	descriptor_tables.clear();
	index_buffer = { 0 };
	index_offset = 0;
	index_size = 0;
	vertex_buffers.clear();
}


endfield_scene_state_tracking *get_endfield_scene_state_tracking(command_list *cmd_list)
{
    if (cmd_list == nullptr)
        return nullptr;

    uint64_t data = 0;
    cmd_list->get_private_data(reinterpret_cast<const uint8_t *>(&__uuidof(endfield_scene_state_tracking)), &data);
    return reinterpret_cast<endfield_scene_state_tracking *>(static_cast<uintptr_t>(data));
}

static endfield_scene_state_tracking &require_scene_state(command_list *cmd_list)
{
    endfield_scene_state_tracking *state = get_endfield_scene_state_tracking(cmd_list);
    if (state == nullptr)
        state = &cmd_list->create_private_data<endfield_scene_state_tracking>();
    return *state;
}
static void on_init_command_list(command_list *cmd_list)
{
	cmd_list->create_private_data<endfield_scene_state_tracking>();
}
static void on_destroy_command_list(command_list *cmd_list)
{
	cmd_list->destroy_private_data<endfield_scene_state_tracking>();
}

static void on_bind_render_targets_and_depth_stencil(command_list *cmd_list, uint32_t count, const resource_view *rtvs, resource_view dsv)
{
	auto &state = require_scene_state(cmd_list);
	state.render_targets.assign(rtvs, rtvs + count);
	state.depth_stencil = dsv;
}

static void on_bind_pipeline(command_list *cmd_list, pipeline_stage stages, pipeline pipeline)
{
	auto &state = require_scene_state(cmd_list);
	state.pipelines[stages] = pipeline;
}

static void on_bind_pipeline_states(command_list *cmd_list, uint32_t count, const dynamic_state *states, const uint32_t *values)
{
	auto &state = require_scene_state(cmd_list);

	for (uint32_t i = 0; i < count; ++i)
	{
		switch (states[i])
		{
		case dynamic_state::primitive_topology:
			state.primitive_topology = static_cast<primitive_topology>(values[i]);
			break;
		case dynamic_state::blend_constant:
			state.blend_constant = values[i];
			break;
		case dynamic_state::sample_mask:
			state.sample_mask = values[i];
			break;
		case dynamic_state::front_stencil_reference_value:
			state.front_stencil_reference_value = values[i];
			break;
		case dynamic_state::back_stencil_reference_value:
			state.back_stencil_reference_value = values[i];
			break;
		}
	}
}

static void on_bind_viewports(command_list *cmd_list, uint32_t first, uint32_t count, const viewport *viewports)
{
	auto &state = require_scene_state(cmd_list);

	const uint32_t total_count = first + count;
	if (state.viewports.size() < total_count)
		state.viewports.resize(total_count);

	for (uint32_t i = 0; i < count; ++i)
		state.viewports[i + first] = viewports[i];
}

static void on_bind_scissor_rects(command_list *cmd_list, uint32_t first, uint32_t count, const rect *rects)
{
	auto &state = require_scene_state(cmd_list);

	const uint32_t total_count = first + count;
	if (state.scissor_rects.size() < total_count)
		state.scissor_rects.resize(total_count);

	for (uint32_t i = 0; i < count; ++i)
		state.scissor_rects[i + first] = rects[i];
}

static void on_bind_descriptor_tables(command_list *cmd_list, shader_stage stages, pipeline_layout layout, uint32_t first, uint32_t count, const descriptor_table *tables)
{
	auto &state = require_scene_state(cmd_list).descriptor_tables[stages];

	if (layout != state.first)
		state.second.clear(); // Layout changed, which resets all descriptor table bindings
	state.first = layout;

	const uint32_t total_count = first + count;
	if (state.second.size() < total_count)
		state.second.resize(total_count);

	for (uint32_t i = 0; i < count; ++i)
		state.second[i + first] = tables[i];
}

static void on_bind_index_buffer(command_list *cmd_list, resource buffer, uint64_t offset, uint32_t index_size)
{
	auto &state = require_scene_state(cmd_list);
	state.index_buffer = buffer;
	state.index_offset = offset;
	state.index_size = index_size;
}

static void on_bind_vertex_buffers(command_list *cmd_list, uint32_t first, uint32_t count,
	const resource *buffers, const uint64_t *offsets, const uint32_t *strides)
{
	auto &state = require_scene_state(cmd_list);
	const uint32_t total_count = first + count;
	if (state.vertex_buffers.size() < total_count)
		state.vertex_buffers.resize(total_count);
	for (uint32_t i = 0; i < count; ++i)
	{
		endfield_scene_state_block::vertex_buffer_binding &binding = state.vertex_buffers[i + first];
		binding.buffer = buffers[i];
		binding.offset = offsets[i];
		binding.stride = strides[i];
	}
}
static void on_reset_command_list(command_list *cmd_list)
{
	auto &state = require_scene_state(cmd_list);
	state.clear();
}

void endfield_scene_state_tracking::register_events()
{
	reshade::register_event<reshade::addon_event::init_command_list>(on_init_command_list);
	reshade::register_event<reshade::addon_event::destroy_command_list>(on_destroy_command_list);

	reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(on_bind_render_targets_and_depth_stencil);
	reshade::register_event<reshade::addon_event::bind_pipeline>(on_bind_pipeline);
	reshade::register_event<reshade::addon_event::bind_pipeline_states>(on_bind_pipeline_states);
	reshade::register_event<reshade::addon_event::bind_viewports>(on_bind_viewports);
	reshade::register_event<reshade::addon_event::bind_scissor_rects>(on_bind_scissor_rects);
	reshade::register_event<reshade::addon_event::bind_descriptor_tables>(on_bind_descriptor_tables);
	reshade::register_event<reshade::addon_event::bind_index_buffer>(on_bind_index_buffer);
	reshade::register_event<reshade::addon_event::bind_vertex_buffers>(on_bind_vertex_buffers);

	reshade::register_event<reshade::addon_event::reset_command_list>(on_reset_command_list);
}
void endfield_scene_state_tracking::unregister_events()
{
	reshade::unregister_event<reshade::addon_event::init_command_list>(on_init_command_list);
	reshade::unregister_event<reshade::addon_event::destroy_command_list>(on_destroy_command_list);

	reshade::unregister_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(on_bind_render_targets_and_depth_stencil);
	reshade::unregister_event<reshade::addon_event::bind_pipeline>(on_bind_pipeline);
	reshade::unregister_event<reshade::addon_event::bind_pipeline_states>(on_bind_pipeline_states);
	reshade::unregister_event<reshade::addon_event::bind_viewports>(on_bind_viewports);
	reshade::unregister_event<reshade::addon_event::bind_scissor_rects>(on_bind_scissor_rects);
	reshade::unregister_event<reshade::addon_event::bind_descriptor_tables>(on_bind_descriptor_tables);
	reshade::unregister_event<reshade::addon_event::bind_index_buffer>(on_bind_index_buffer);
	reshade::unregister_event<reshade::addon_event::bind_vertex_buffers>(on_bind_vertex_buffers);

	reshade::unregister_event<reshade::addon_event::reset_command_list>(on_reset_command_list);
}
