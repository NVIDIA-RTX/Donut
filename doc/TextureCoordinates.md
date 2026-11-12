# Texture coordinate storage

Donut supports FP32 (default), FP16, and bounds-normalized UNORM16 texture coordinates on DX12 and Vulkan. Both 16-bit formats halve the vertex UV payload; shaders still use `float2`.

| `TexCoordFormat` | Bytes per UV pair | Input assembler format | Decode metadata |
| --- | ---: | --- | --- |
| `Float32` | 8 | `RG32_FLOAT` | None |
| `Float16` | 4 | `RG16_FLOAT` | None |
| `Unorm16` | 4 | `RG16_UNORM` | FP32 scale and offset, 16 bytes per UV set |

## Configuration

Set the format before importing a scene, including with `LoadWithThreadPool`:

```cpp
scene.SetDefaultTexCoordFormat(donut::engine::TexCoordFormat::Unorm16);
scene.Load("scene.json");
```

This affects subsequent imports; existing groups and queued loads retain their selected format. Direct importer users can pass the format to `GltfImporter(fs, sceneTypeFactory, texCoordFormat)`; omission keeps FP32. This storage policy is independent of the glTF accessor encoding.

For a per-group override, set `mesh->buffers->texCoordFormat` before the first GPU upload through `FinishedLoading`, `RefreshBuffers`, or `Refresh`. Do not change it after vertex-buffer creation. All meshes and both UV streams in a `BufferGroup` share the format. CPU UV arrays remain `float2`; upload packs them, and skinned buffers inherit the actual format and decode metadata.

## Precision and bounds

- **FP16:** supports negative and tiled UVs, with less fractional precision at large magnitudes. Nonfinite values or magnitudes above 65504 cause the entire group to fall back to FP32.
- **UNORM16:** normalizes each UV set's bounds automatically; source UVs need not fit in `[0,1]`. Nonfinite values or bounds that cannot be represented safely cause the entire group to fall back to FP32.

Inspect `texCoordFormat` after upload for the actual format. Fallback checks do not enforce visual quality; retain FP32 where texture detail or alpha-tested edges require it.

UNORM16 encodes each component as:

```text
scale = maximumUV - minimumUV
offset = minimumUV
packedUV = round(clamp((sourceUV - offset) / scale, 0, 1) * 65535)
decodedUV = (packedUV / 65535) * scale + offset
```

Zero-width axes use zero scale and packed value, reconstructing the constant offset. Bounds are per mesh vertex range and UV set; overlapping ranges share merged bounds. Outliers reduce precision within a range. Ideal quantization error is at most `scale / (2 * 65535)`, plus FP32 reconstruction rounding.

Decode ranges are available through `BufferGroup::texCoordDecodeRanges` and `getTexCoordDecodeRange(vertexIndex)`, using buffer-relative indices. Use `getTexCoordStride()` for CPU offsets. Total memory savings also depend on 16-byte attribute alignment and decode metadata: each `GeometryData` record gains 32 bytes for the two UV sets.

## Rendering and custom passes

Depth, Forward, and GBuffer passes support all formats through input-assembler and buffer-load paths; Material ID inherits GBuffer's buffer-load support. The shader helpers use HLSL 2021 templates: compile DXC shaders with `-HV 2021` (ShaderMake `--hlsl2021`).

`CreateParameters::useStockInputAssemblerSpecializations` defaults to `false`, preserving custom input shaders, layouts, binding factories, and full per-draw constants. To permit the built-in IA specializations:

```cpp
donut::render::DepthPass::CreateParameters params;
params.useInputAssembler = true;
params.useStockInputAssemblerSpecializations = true;
```

With this opt-in, FP32/FP16 IA draws replace the `CreateVertexShader` result with the built-in `DECODE_TEXCOORD=0` shader and omit input bindings and push constants. UNORM16 retains the general shader and decoding but shares built-in input bindings, bypassing `CreateInputBindingSet` overrides. `RenderView` can cache unchanged UNORM constants; direct calls still write the required constants. Buffer-load rendering is unaffected, and both settings support every UV format.

Leave the flag `false` when relying on custom vertex behavior, input-binding hooks, or shader stages/draw code requiring the omitted constants. Matching the stock shader interface does not preserve custom behavior when that shader is replaced. Opted-in layouts must match the built-in inputs; pixel-shader overrides may opt in if they do not require omitted constants. Custom loaders of the stock `input_assembler` entry must include its `DECODE_TEXCOORD` permutation.

`RenderView` reruns `SetupMaterial` when the material or buffer group changes, selecting the current format's pipeline and input bindings even when adjacent meshes share a material.

Override `CreateInputLayout(params, texCoordFormat)` for format-specific layouts; remove the old `vertexShader` argument from overrides when migrating. `CreateInputLayout(params)` and protected `m_InputLayout` serve FP32; assign the member before pipeline creation. Compact formats use separate cached layouts. UNORM16 input-assembler values are already normalized; apply scale and offset once with `DecodeTexCoord`.

### When to use the specialized path

Consider it for **CPU-bound stock IA passes with many small draws**, such as depth/shadow, GBuffer, or Forward rendering:

- **FP32/FP16 batches:** avoid per-draw input constant updates, including when switching between these two formats.
- **UNORM16 batches through `RenderView`:** reuse decode constants while scale/offset and graphics state remain unchanged. Frequent decode, material, or buffer changes reduce this benefit.
- **Mixed floating-point/UNORM16 draws:** profile carefully, especially on DX12. Switching binding layouts can outweigh saved updates; synthetic tests showed a CPU regression in this case.

Few large or heavily instanced draws offer less opportunity to save submission work. The option does not affect buffer-load, mesh-shader, or ray-tracing paths. Synthetic tests on an RTX 5090 and Threadripper 9980X showed CPU benefits, but no meaningful GPU gain in the vertex-heavy cases; they do not establish application frame-rate gains.

Keep the default until measurements justify opting in. Compare both settings in warmed Release builds with validation/debug layers disabled, measuring CPU recording/submission and GPU time separately. Use representative draw counts, format ordering, and material changes on each target API and GPU.

## Custom shader migration

Update application ray tracing shaders and custom vertex-buffer readers before enabling 16-bit storage. `GeometryData::texCoordFormat` identifies FP32 (`0`), FP16 (`1`), or UNORM16 (`2`). Include `donut/shaders/bindless.h` and guard absent attributes:

```hlsl
float2 LoadGeometryUV(ByteAddressBuffer vertexBuffer, GeometryData geometry, uint vertexIndex)
{
    if (geometry.texCoord1Offset == ~0u)
        return float2(0, 0);
    return LoadGeometryTexCoord(vertexBuffer, geometry, vertexIndex, 0);
}
```

Select the buffer using `geometry.vertexBufferIndex`; `vertexIndex` is geometry-relative because the stored byte offset already includes mesh and geometry offsets. For the second UV set, guard `texCoord2Offset` and pass `1` as the last argument.

Alternatively, use `LoadTexCoord(buffer, offset, vertexIndex, format, scaleBias)`; its older four-argument overload leaves UNORM16 values normalized. Use `GetTexCoordStride(format)` for shader offsets instead of the legacy 8-byte `c_SizeOfTexcoord`. Material operations require decoded UVs; scale explicit gradients from packed UVs by the decode scale.

**Rebuild Donut and application shaders together, including FP32-only applications.** `GeometryData` grows from 64 to 96 bytes, and Depth/Forward/GBuffer push-constant structures grow to 48 bytes. Update hard-coded strides and layouts. Decoding uses ordinary 32-bit operations and needs no native 16-bit shader arithmetic.

## Tests

Enable `DONUT_WITH_UNIT_TESTS` and build `donut_shaders` and `donut_all_tests`. `test_texcoords` runs CPU checks by default; raster tests require GPU arguments:

```text
test_texcoords -dx12 --gpu <Donut shaders>/dxil --debug-runtime
test_texcoord_raster -dx12 --gpu <Donut shaders>/dxil --test-shaders <Donut test build>/shaders/dxil --debug-runtime
```

For Vulkan use `-vk`/`spirv`. GPU tests enable NVRHI validation; `--debug-runtime` additionally enables native validation. Vulkan native validation requires `VK_LAYER_KHRONOS_validation`; set `VK_KHRONOS_VALIDATION_ENABLE_MESSAGE_LIMIT=false` for the full raster suite. Tests fail on logged errors, including teardown errors.

Coverage includes all formats, both UV streams, fallback, shared/overlapping ranges, skinning, IA/buffer-load rendering, custom passes, cache resets, and reinitialization. CTest skips the raster test without GPU arguments.
