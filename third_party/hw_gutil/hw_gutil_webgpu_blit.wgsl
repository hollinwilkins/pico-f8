// Copyright (C) 2026 Hollin Wilkins
// SPDX-License-Identifier: Zlib

const GAMMA_CORRECT_NONE = 0;
const GAMMA_CORRECT_ENABLED = 1;

@group(0) @binding(0)
var<uniform> ubo: UBO;

struct UBO {
    width: u32,
    height: u32
}

@group(1) @binding(0)
var src_texture: texture_2d<f32>;
@group(1) @binding(1)
var src_sampler: sampler;

struct BlitInstance {
    @location(0)
    src_bounds: vec4f,

    @location(1)
    dst_bounds: vec4f,

    @location(2)
    flags: u32,
}

struct VertexOutput {
    @builtin(position)
    position: vec4<f32>,

    @location(0)
    uv: vec2<f32>,

    @location(1) @interpolate(flat)
    flags: u32,
}

@vertex
fn vs_main(
    @builtin(vertex_index) vertex_index: u32,
    instance: BlitInstance,
) -> VertexOutput {
    let target_dimensions = vec2<f32>(f32(ubo.width), f32(ubo.height));
    let dst_pixels = vec2<f32>(
        instance.dst_bounds.x + (f32(vertex_index & 1u) * (instance.dst_bounds.z - instance.dst_bounds.x)),
        instance.dst_bounds.y + (f32(vertex_index >> 1u) * (instance.dst_bounds.w - instance.dst_bounds.y)),
    );
    let dst_ndc = dst_pixels / target_dimensions * vec2<f32>(2.0, -2.0) + vec2<f32>(-1.0, 1.0);

    let tex_dimensions = textureDimensions(src_texture);
    let src_pixels = vec2<f32>(
        instance.src_bounds.x + (f32(vertex_index & 1u) * (instance.src_bounds.z - instance.src_bounds.x)),
        instance.src_bounds.y + (f32(vertex_index >> 1u) * (instance.src_bounds.w - instance.src_bounds.y)),
    );
    let src_uv = src_pixels / vec2<f32>(tex_dimensions);

    return VertexOutput(
        vec4f(
            dst_ndc,
            0.0,
            1.0,
        ),
        src_uv,
        instance.flags
    );
}

struct FragmentOutput {
    @location(0)
    color: vec4f,
}

@fragment
fn fs_main(
    vertex: VertexOutput,
) -> FragmentOutput {
    var color: vec4<f32> = textureSample(src_texture, src_sampler, vertex.uv);
    let gamma_correct: bool = (vertex.flags & GAMMA_CORRECT_ENABLED) != 0;
    color = select(
        color,
        gamma_correct_color(color),
        gamma_correct
    );

    return FragmentOutput(color);
}

fn gamma_correct_color(color: vec4<f32>) -> vec4<f32> {
    return vec4<f32>(
        gamma_correct_rgb(color.rgb),
        color.a
    );
}

fn gamma_correct_rgb(rgb: vec3<f32>) -> vec3<f32> {
    let abs_v = abs(rgb);
    let sign_v = sign(rgb);

    let corrected = select(
        1.055 * pow(abs_v, vec3<f32>(1.0 / 2.4)) - 0.055,
        abs_v * 12.92,
        abs_v <= vec3<f32>(0.0031308)
    );

    return sign_v * corrected;
}

/*
hw_gutil_webgpu_blit.wgsl is a shader for blitting textures
Copyright (C) 2026 Hollin Wilkins

This library is free software; you can redistribute it and/or
modify it under the terms of the GNU Lesser General Public
License as published by the Free Software Foundation; either
version 3 of the License, or (at your option) any later version.

This library is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
Lesser General Public License for more details.

You should have received a copy of the GNU Lesser General Public
License along with this library; if not, write to the Free Software
Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
*/
