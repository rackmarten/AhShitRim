#include "body/ModelView.h"

#include <DirectXPackedVector.h>

#include <map>
#include <memory>
#include <tuple>

#include "albedo.h"
#include "pixel_key.h"
#include "body.h"
#include "skin_model.h"
#include "vehicle_lights.h"

namespace AhShitRim::ModelView
{
    namespace
    {
        namespace W32 = REX::W32;

        // A vanilla mesh whose first plain BSTriShape is cloned for every shape built here (as in
        // PerkeleRim): the game has no constructor we can call, and a clone comes out of the game's
        // own allocator. Its data, shader and texture are all replaced.
        constexpr const char* kTemplateModel = "Meshes\\Furniture\\Cart\\CartFurnStatic01.nif";

        // Vertex layout: full precision position + bitangent x, half UV, byte normal + bitangent y,
        // byte tangent + bitangent z (how Skyrim SE stores static meshes; PerkeleRim's ModelView).
        constexpr std::uint32_t kStride = 28;
        constexpr std::uint32_t kUvOffset = 16;
        constexpr std::uint32_t kNormalOffset = 20;
        constexpr std::uint32_t kTangentOffset = 24;

        // CJ fits in this sphere around his feet whatever he does (a jump, a roll), and so does what he
        // holds; a vehicle's parts in the other around its position (a Sandking is about 6 m long).
        const RE::NiPoint3     kBodyBoundCenter{ 0.0f, 0.0f, 70.0f };
        constexpr float        kBodyBoundRadius = 160.0f;
        constexpr float        kVehicleBoundRadius = 600.0f;
        constexpr std::uint8_t kCutoutThreshold = 128;

        struct Shape
        {
            RE::NiPointer<RE::BSTriShape> shape;
            W32::ID3D11Buffer*            buffer = nullptr;  // dynamic: rewritten every frame
            std::uint32_t                 mesh = 0;          // index into Built::model.meshes
            std::vector<std::uint8_t>     vertices;          // packed, UVs filled in once
            RE::BSLightingShaderProperty* lampShader = nullptr;  // a vehicle lamp's mesh: its shader, glowing while the lamp burns
            std::uint8_t                  lamp = 0;          // and that lamp's kLight bit
            RE::NiSourceTexture*          offTexture = nullptr;  // its texture unlit, and while it burns (San Andreas's lights-on
            RE::NiSourceTexture*          onTexture = nullptr;   // texture brightened, VehicleLights::Glowing)
            float                         offAlpha = 1.0f;       // its material's alpha unlit (glass); solid while it burns
            bool                          lit = false;
        };

        // The textures made for a model. A copy (a homie wearing the same one) draws with the original's: a skin mod's big
        // texture is in video memory once, however many wear it.
        struct TextureSet
        {
            std::vector<RE::NiSourceTexture*> own;  // one per texture of the model
            std::map<std::tuple<std::int32_t, std::uint32_t, bool>, RE::NiSourceTexture*> tinted;
            std::map<std::int32_t, RE::NiSourceTexture*>  glowing;
            std::map<std::uint32_t, RE::NiSourceTexture*> colours;
        };

        // A received model, built once: never destroyed (the game's destructors expect geometry it
        // built itself), only hidden while it isn't shown.
        struct Built
        {
            std::uint32_t                    id = 0;
            std::shared_ptr<const std::vector<std::uint8_t>> blob;  // what `model` points into, shared with its copies
            std::shared_ptr<TextureSet>      textures;              // and so are these
            SkinModel::Model                 model;
            RE::NiPointer<RE::NiNode>        node;
            std::vector<Shape>               shapes;
            bool                             shown = false;
            std::uint64_t                    shownFrame = 0;  // State::frame of the last Show
            std::vector<Protocol::BodyBone>  posed;           // the bones its buffers hold: a parked vehicle isn't skinned again
            std::uint64_t                    posedHidden = 0;  // and the parts they hid (v19)
            int                              lampLogs = 0;     // its lamps' switching logged this many times
            bool                             sentBySanAndreas = false;  // San Andreas's own model (Build), not one made here
        };

        struct State
        {
            SkinModel::Assembler                         assembler;
            bool                                         dropLogged = false;
            RE::NiPointer<RE::NiNode>                    templateModel;
            RE::BSTriShape*                              templateShape = nullptr;
            bool                                         templateFailed = false;
            std::map<std::uint32_t, std::unique_ptr<Built>> models;  // every one built, by id
            std::vector<RE::NiPointer<RE::NiSourceTexture>> textures;  // never destroyed, as in PerkeleRim
            std::map<Pixels::Key, RE::NiSourceTexture*>  byPixels;  // the same ones by what's in them: a model sent again uses them again
            RE::NiSourceTexture*                         flatNormal = nullptr;
            RE::NiPointer<RE::NiAlphaProperty>           cutout;
            RE::NiPointer<RE::NiAlphaProperty>           blend;
            RE::NiPointer<RE::NiAlphaProperty>           additive;
            W32::ID3D11DeviceContext*                    context = nullptr;
            bool                                         mapFailLogged = false;
            std::uint64_t                                frame = 1;
            std::vector<Body::Matrix34>                  bones;
            VehicleLights::Tuning                        lampTuning;
            Albedo::Curve                                albedo;
        } state;

        Built* Find(std::uint32_t a_id)
        {
            const auto found = state.models.find(a_id);
            return found != state.models.end() && !found->second->shapes.empty() ? found->second.get() : nullptr;
        }

        std::uint8_t Byte(float a_unit) { return static_cast<std::uint8_t>(std::clamp(std::lround((a_unit + 1.0f) * 127.5f), 0L, 255L)); }

        bool LoadTemplate()
        {
            if (state.templateShape || state.templateFailed) {
                return state.templateShape != nullptr;
            }
            state.templateFailed = true;
            if (RE::BSModelDB::Demand(kTemplateModel, state.templateModel, {}) != RE::BSResource::ErrorCode::kNone || !state.templateModel) {
                SKSE::log::warn("model view: template {} did not load", kTemplateModel);
                return false;
            }
            RE::BSVisit::TraverseScenegraphGeometries(state.templateModel.get(), [](RE::BSGeometry* a_geometry) {
                const auto* rtti = a_geometry->GetRTTI();
                if (rtti && std::string_view(rtti->GetName()) == "BSTriShape" && !a_geometry->GetGeometryRuntimeData().skinInstance) {
                    state.templateShape = a_geometry->AsTriShape();
                    return RE::BSVisit::BSVisitControl::kStop;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            if (!state.templateShape) {
                SKSE::log::warn("model view: no plain BSTriShape in {}", kTemplateModel);
                return false;
            }
            state.templateFailed = false;
            return true;
        }

        // A GPU texture and its view wrapped in a NiSourceTexture the lighting shader can bind, put
        // together by hand (the game only makes them while loading a file), as in PerkeleRim.
        RE::NiSourceTexture* Wrap(W32::ID3D11Texture2D* a_texture, W32::ID3D11ShaderResourceView* a_view, std::uint32_t a_width,
            std::uint32_t a_height, std::uint32_t a_mips, const std::string& a_name)
        {
            auto* renderer = static_cast<RE::BSGraphics::Texture*>(RE::malloc(sizeof(RE::BSGraphics::Texture)));
            std::memset(renderer, 0, sizeof(*renderer));
            renderer->texture = a_texture;
            renderer->resourceView = a_view;
            renderer->width = static_cast<std::uint16_t>(a_width);
            renderer->height = static_cast<std::uint16_t>(a_height);
            renderer->mips = static_cast<std::uint8_t>(a_mips);
            renderer->refCount = 1;

            static REL::Relocation<std::uintptr_t> vtable{ RE::NiSourceTexture::VTABLE[0] };
            auto* source = static_cast<RE::NiSourceTexture*>(RE::malloc(sizeof(RE::NiSourceTexture)));
            std::memset(source, 0, sizeof(*source));
            *reinterpret_cast<std::uintptr_t*>(source) = vtable.address();
            source->name = a_name.c_str();
            source->rendererTexture = renderer;
            return source;
        }

        // Each mip level a 2x2 box filter of the one above.
        std::vector<std::vector<std::uint8_t>> Mips(std::uint32_t a_width, std::uint32_t a_height, const std::uint8_t* a_rgba)
        {
            std::vector<std::vector<std::uint8_t>> levels;
            levels.emplace_back(a_rgba, a_rgba + static_cast<std::size_t>(a_width) * a_height * 4);
            std::uint32_t w = a_width, h = a_height;
            while (w > 1 || h > 1) {
                const std::uint32_t       nw = (std::max)(1u, w / 2), nh = (std::max)(1u, h / 2);
                const auto&               src = levels.back();
                std::vector<std::uint8_t> dst(static_cast<std::size_t>(nw) * nh * 4);
                for (std::uint32_t y = 0; y < nh; y++) {
                    for (std::uint32_t x = 0; x < nw; x++) {
                        const std::uint32_t x0 = x * 2, x1 = (std::min)(x0 + 1, w - 1);
                        const std::uint32_t y0 = y * 2, y1 = (std::min)(y0 + 1, h - 1);
                        for (std::uint32_t c = 0; c < 4; c++) {
                            const std::uint32_t sum = src[(y0 * w + x0) * 4 + c] + src[(y0 * w + x1) * 4 + c] + src[(y1 * w + x0) * 4 + c] +
                                                      src[(y1 * w + x1) * 4 + c];
                            dst[(y * nw + x) * 4 + c] = static_cast<std::uint8_t>((sum + 2) / 4);
                        }
                    }
                }
                levels.push_back(std::move(dst));
                w = nw;
                h = nh;
            }
            return levels;
        }

        // The texture with these pixels: the one there is, or a new one called a_name.
        RE::NiSourceTexture* MakeTexture(std::uint32_t a_width, std::uint32_t a_height, const std::uint8_t* a_rgba, const std::string& a_name)
        {
            const auto key = Pixels::KeyOf(a_width, a_height, a_rgba);
            if (const auto had = state.byPixels.find(key); had != state.byPixels.end()) {
                return had->second;
            }
            auto* device = RE::BSGraphics::Renderer::GetDevice();
            if (!device) {
                return nullptr;
            }
            const auto               levels = Mips(a_width, a_height, a_rgba);
            W32::D3D11_TEXTURE2D_DESC desc{};
            desc.width = a_width;
            desc.height = a_height;
            desc.mipLevels = static_cast<std::uint32_t>(levels.size());
            desc.arraySize = 1;
            desc.format = W32::DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.sampleDesc = { 1, 0 };
            desc.usage = W32::D3D11_USAGE_IMMUTABLE;
            desc.bindFlags = W32::D3D11_BIND_SHADER_RESOURCE;
            std::vector<W32::D3D11_SUBRESOURCE_DATA> init;
            std::uint32_t                            w = a_width;
            for (const auto& level : levels) {
                init.push_back({ level.data(), w * 4, 0 });
                w = (std::max)(1u, w / 2);
            }
            W32::ID3D11Texture2D* texture = nullptr;
            if (!W32::SUCCESS(device->CreateTexture2D(&desc, init.data(), &texture)) || !texture) {
                SKSE::log::warn("model view: CreateTexture2D {}x{} failed", a_width, a_height);
                return nullptr;
            }
            W32::ID3D11ShaderResourceView* view = nullptr;
            if (!W32::SUCCESS(device->CreateShaderResourceView(texture, nullptr, &view)) || !view) {
                texture->Release();
                SKSE::log::warn("model view: CreateShaderResourceView failed");
                return nullptr;
            }
            auto* source = Wrap(texture, view, a_width, a_height, static_cast<std::uint32_t>(levels.size()), a_name);
            state.textures.emplace_back(source);
            state.byPixels.emplace(key, source);
            return source;
        }

        // A normal map pointing straight out with alpha 0: Skyrim reads the specular mask from the
        // normal map's alpha, and its default one has it at full, so everything shone white in the
        // sun (PerkeleRim).
        RE::NiSourceTexture* FlatNormal()
        {
            if (!state.flatNormal) {
                std::vector<std::uint8_t> pixels;
                for (int i = 0; i < 16 * 16; i++) {
                    pixels.insert(pixels.end(), { 128, 128, 255, 0 });
                }
                state.flatNormal = MakeTexture(16, 16, pixels.data(), "AhShitRim\\FlatNormal");
            }
            return state.flatNormal;
        }

        // An alpha property, put together by hand like the textures.
        RE::NiAlphaProperty* MakeAlpha(std::uint16_t a_flags)
        {
            static REL::Relocation<std::uintptr_t> vtable{ RE::NiAlphaProperty::VTABLE[0] };
            auto* alpha = static_cast<RE::NiAlphaProperty*>(RE::malloc(sizeof(RE::NiAlphaProperty)));
            std::memset(alpha, 0, sizeof(*alpha));
            *reinterpret_cast<std::uintptr_t*>(alpha) = vtable.address();
            alpha->alphaFlags = a_flags;
            alpha->alphaThreshold = kCutoutThreshold;
            return alpha;
        }

        // Alpha testing "greater than threshold" without blending (0x12EC, as vanilla NIFs).
        RE::NiAlphaProperty* Cutout()
        {
            if (!state.cutout) {
                state.cutout.reset(MakeAlpha(0x12EC));
            }
            return state.cutout.get();
        }

        // Source alpha blended over what's behind (0x00ED, as vanilla glass): a vehicle's windows.
        RE::NiAlphaProperty* Blend()
        {
            if (!state.blend) {
                state.blend.reset(MakeAlpha(0x00ED));
            }
            return state.blend.get();
        }

        // Source alpha added onto what's behind (0x000D): San Andreas's glowing particles.
        RE::NiAlphaProperty* Additive()
        {
            if (!state.additive) {
                state.additive.reset(MakeAlpha(0x000D));
            }
            return state.additive.get();
        }

        RE::BSGraphics::VertexDesc VertexDesc()
        {
            using V = RE::BSGraphics::Vertex;
            const std::uint64_t flags = V::VF_VERTEX | V::VF_UV | V::VF_NORMAL | V::VF_TANGENT | V::VF_FULLPREC;
            const std::uint64_t raw = (kStride / 4) | (flags << 44);
            RE::BSGraphics::VertexDesc desc;
            std::memcpy(&desc, &raw, sizeof(raw));
            desc.SetAttributeOffset(V::VA_TEXCOORD0, kUvOffset);
            desc.SetAttributeOffset(V::VA_NORMAL, kNormalOffset);
            desc.SetAttributeOffset(V::VA_BINORMAL, kTangentOffset);
            return desc;
        }

        // Any unit vector at right angles to a_n: with the flat normal map only the vertex normal
        // shades, so the tangent frame just has to be valid.
        Body::Vec3 Tangent(const Body::Vec3& a_n)
        {
            const Body::Vec3 axis = std::abs(a_n.z) < 0.9f ? Body::Vec3{ 0, 0, 1 } : Body::Vec3{ 1, 0, 0 };
            return Body::Normalize(Body::Cross(axis, a_n));
        }

        void Pack(std::uint8_t* a_out, const Body::Vec3& a_p, const Body::Vec3& a_n)
        {
            const auto  t = Tangent(a_n);
            const auto  b = Body::Cross(a_n, t);
            const float position[4] = { a_p.x, a_p.y, a_p.z, b.x };
            std::memcpy(a_out, position, sizeof(position));
            const std::uint8_t normal[4] = { Byte(a_n.x), Byte(a_n.y), Byte(a_n.z), Byte(b.y) };
            std::memcpy(a_out + kNormalOffset, normal, sizeof(normal));
            const std::uint8_t tangent[4] = { Byte(t.x), Byte(t.y), Byte(t.z), Byte(b.z) };
            std::memcpy(a_out + kTangentOffset, tangent, sizeof(tangent));
        }

        RE::BSLightingShaderProperty* MakeShader(RE::NiSourceTexture* a_diffuse, bool a_blend, float a_alpha, bool a_twoSided)
        {
            auto& shaderState = *RE::BSGraphics::State::GetSingleton();
            auto* material = RE::BSLightingShaderMaterialBase::CreateMaterial<RE::BSLightingShaderMaterial>();
            material->diffuseTexture = RE::NiPointer<RE::NiSourceTexture>(a_diffuse ? a_diffuse : shaderState.GetRuntimeData().defaultTextureWhite.get());
            auto* normal = FlatNormal();
            material->normalTexture = normal ? RE::NiPointer<RE::NiSourceTexture>(normal) : shaderState.GetRuntimeData().defaultTextureNormalMap;
            auto* shader = RE::BSLightingShaderProperty::Create();
            shader->SetMaterial(material, true);  // the material is left alive: destroying it crashed PerkeleRim
            auto* own = static_cast<RE::BSLightingShaderMaterialBase*>(shader->material);
            own->diffuseTexture = material->diffuseTexture;
            own->normalTexture = material->normalTexture;
            own->materialAlpha = a_alpha;
            own->specularColorScale = 0.0f;
            using F = RE::BSShaderProperty::EShaderPropertyFlag;
            // Both sides drawn: CJ is a closed mesh, so the far side is behind the near one anyway, and
            // a winding San Andreas and Skyrim read differently can't turn him inside out. A mesh of
            // twins (a weapon's, SkinModel::OneSided) gets one side only, as in San Andreas. A blended
            // mesh (glass) doesn't write depth, so what's behind it still shows.
            shader->flags.set(F::kReceiveShadows);
            shader->flags.set(F::kZBufferTest);
            if (a_blend) {
                shader->flags.reset(F::kZBufferWrite);
            } else {
                shader->flags.set(F::kZBufferWrite);
            }
            if (a_twoSided) {
                shader->flags.set(F::kTwoSided);
            } else {
                shader->flags.reset(F::kTwoSided);
            }
            return shader;
        }

        // A shape for one mesh, its vertex buffer dynamic so Show can pose it every frame.
        bool MakeShape(Built& a_built, std::uint32_t a_mesh, RE::NiSourceTexture* a_diffuse, bool a_twoSided, Shape& a_out)
        {
            const auto& mesh = a_built.model.meshes[a_mesh];
            auto*       device = RE::BSGraphics::Renderer::GetDevice();
            if (!device || mesh.vertexCount == 0 || mesh.indexCount == 0) {
                return false;
            }
            a_out.mesh = a_mesh;
            a_out.vertices.assign(static_cast<std::size_t>(mesh.vertexCount) * kStride, 0);
            for (std::uint32_t i = 0; i < mesh.vertexCount; i++) {
                const auto v = mesh.Vertex(i);
                std::uint8_t* out = a_out.vertices.data() + static_cast<std::size_t>(i) * kStride;
                Pack(out, { v.position[0], v.position[1], v.position[2] }, Body::Normalize({ v.normal[0], v.normal[1], v.normal[2] }));
                const std::uint16_t uv[2] = { DirectX::PackedVector::XMConvertFloatToHalf(v.uv[0]), DirectX::PackedVector::XMConvertFloatToHalf(v.uv[1]) };
                std::memcpy(out + kUvOffset, uv, sizeof(uv));
            }
            const std::size_t vertexBytes = a_out.vertices.size();
            const std::size_t indexBytes = static_cast<std::size_t>(mesh.indexCount) * 2;
            auto*             rawVertices = static_cast<std::uint8_t*>(RE::malloc(vertexBytes));
            auto*             rawIndices = static_cast<std::uint16_t*>(RE::malloc(indexBytes));
            std::memcpy(rawVertices, a_out.vertices.data(), vertexBytes);
            for (std::uint32_t i = 0; i < mesh.indexCount; i++) {
                rawIndices[i] = mesh.Index(i);
            }

            W32::ID3D11Buffer*          vb = nullptr;
            W32::ID3D11Buffer*          ib = nullptr;
            W32::D3D11_BUFFER_DESC      vdesc{ static_cast<std::uint32_t>(vertexBytes), W32::D3D11_USAGE_DYNAMIC, W32::D3D11_BIND_VERTEX_BUFFER,
                     W32::D3D11_CPU_ACCESS_WRITE, 0, 0 };
            W32::D3D11_BUFFER_DESC      idesc{ static_cast<std::uint32_t>(indexBytes), W32::D3D11_USAGE_IMMUTABLE, W32::D3D11_BIND_INDEX_BUFFER, 0, 0, 0 };
            W32::D3D11_SUBRESOURCE_DATA vinit{ rawVertices, 0, 0 };
            W32::D3D11_SUBRESOURCE_DATA iinit{ rawIndices, 0, 0 };
            if (!W32::SUCCESS(device->CreateBuffer(&vdesc, &vinit, &vb)) || !W32::SUCCESS(device->CreateBuffer(&idesc, &iinit, &ib))) {
                if (vb) {
                    vb->Release();
                }
                RE::free(rawVertices);
                RE::free(rawIndices);
                SKSE::log::warn("model view: CreateBuffer failed for mesh {}", a_mesh);
                return false;
            }
            auto* data = static_cast<RE::BSGraphics::TriShape*>(RE::malloc(sizeof(RE::BSGraphics::TriShape)));
            std::memset(data, 0, sizeof(*data));
            data->vertexBuffer = vb;
            data->indexBuffer = ib;
            data->vertexDesc = VertexDesc();
            data->refCount = 1;
            data->rawVertexData = rawVertices;
            data->rawIndexData = rawIndices;

            RE::NiPointer<RE::BSTriShape> shape(static_cast<RE::BSTriShape*>(state.templateShape->Clone()));
            const bool vehicle = a_built.model.kind == Protocol::kSkinModelVehicle;
            shape->name = vehicle ? "AhShitRimVehicle" : a_built.model.kind == Protocol::kSkinModelWeapon ? "AhShitRimWeapon" : "AhShitRimCJ";
            shape->local = RE::NiTransform();
            auto& geometry = shape->GetGeometryRuntimeData();
            geometry.rendererData = data;
            geometry.vertexDesc = data->vertexDesc;
            geometry.skinInstance.reset();
            const bool blend = (mesh.flags & Protocol::kSkinMeshBlend) != 0;
            geometry.alphaProperty.reset(blend ? ((mesh.flags & Protocol::kSkinMeshAdditive) != 0 ? Additive() : Blend()) : (mesh.flags & Protocol::kSkinMeshCutout) != 0 ? Cutout() : nullptr);
            auto& counts = shape->GetTrishapeRuntimeData();
            counts.vertexCount = static_cast<std::uint16_t>(mesh.vertexCount);
            counts.triangleCount = static_cast<std::uint16_t>(mesh.indexCount / 3);
            auto& bound = shape->GetModelData().modelBound;
            bound.center = vehicle ? RE::NiPoint3() : kBodyBoundCenter;
            bound.radius = vehicle ? kVehicleBoundRadius : kBodyBoundRadius;
            auto* shader = MakeShader(a_diffuse, blend, blend ? mesh.color[3] / 255.0f : 1.0f, a_twoSided);
            // A vehicle lamp's mesh glows by itself while the lamp burns, as San Andreas draws it at full ambient then: its own
            // emissive, which Skyrim's shader adds to the light on it before the texture, so the lamp keeps its colours.
            if (const auto lamp = vehicle ? VehicleLights::LampOfMesh(mesh.flags) : std::uint8_t{ 0 }; lamp != 0) {
                shader->flags.set(RE::BSShaderProperty::EShaderPropertyFlag::kOwnEmit);
                if (!shader->emissiveColor) {
                    shader->emissiveColor = static_cast<RE::NiColor*>(RE::malloc(sizeof(RE::NiColor)));  // never freed, as the shapes
                }
                if (shader->emissiveColor) {
                    *shader->emissiveColor = RE::NiColor(1.0f, 1.0f, 1.0f);
                }
                shader->emissiveMult = 0.0f;
                a_out.lampShader = shader;
                a_out.lamp = lamp;
                a_out.offAlpha = static_cast<RE::BSLightingShaderMaterialBase*>(shader->material)->materialAlpha;
            }
            geometry.shaderProperty.reset(shader);
            shader->SetupGeometry(shape.get());
            shader->FinishSetupGeometry(shape.get());
            a_out.shape = shape;
            a_out.buffer = vb;
            return true;
        }

        // a_sentBySanAndreas: a model San Andreas sent (or a copy of one), drawn from its own textures; not one made here.
        // a_like: the model it is a copy of, null for a new one.
        void Build(std::uint32_t a_id, std::shared_ptr<const std::vector<std::uint8_t>> a_blob, bool a_sentBySanAndreas, const Built* a_like = nullptr)
        {
            const auto start = std::chrono::steady_clock::now();
            if (!LoadTemplate()) {
                return;
            }
            auto built = std::make_unique<Built>();
            built->id = a_id;
            built->blob = a_blob;
            built->sentBySanAndreas = a_sentBySanAndreas;
            auto model = SkinModel::Parse(built->blob->data(), built->blob->size());
            if (!model) {
                SKSE::log::warn("model view: model {:08X} is malformed ({} bytes)", a_id, a_blob->size());
                return;
            }
            built->model = std::move(*model);
            // San Andreas's own vehicle's colours brought into the range Skyrim's lighting expects (Albedo::ToSkyrim: its
            // whites were lit signs at night), all but its lamps' (they glow by their texture). Not CJ's or the weapons', nor
            // the models made here that only borrow a vehicle's bounds (coronas, particles, smoke).
            // The textures themselves are rolled once; a lamp's gets a copy as San Andreas has it (tint, below).
            const bool roll = a_sentBySanAndreas && built->model.kind == Protocol::kSkinModelVehicle;
            built->textures = a_like ? a_like->textures : std::make_shared<TextureSet>();
            auto& textures = built->textures->own;
            for (std::size_t i = textures.size(); i < built->model.textures.size(); i++) {
                const auto& t = built->model.textures[i];
                const auto  name = std::format("AhShitRim\\{:08X}\\{}", a_id, i);
                if (roll) {
                    std::vector<std::uint8_t> pixels(t.rgba, t.rgba + static_cast<std::size_t>(t.width) * t.height * 4);
                    Albedo::ToSkyrim(pixels.data(), pixels.size() / 4, state.albedo);
                    textures.push_back(MakeTexture(t.width, t.height, pixels.data(), name));
                } else {
                    textures.push_back(MakeTexture(t.width, t.height, t.rgba, name));
                }
            }
            // San Andreas multiplies a material's texture by its colour (a vehicle's paint is a grey
            // texture in the vehicle's colour); Skyrim's shader has no such tint, so each texture and
            // colour pair gets a tinted copy (rolled or not as the mesh is).
            auto& tinted = built->textures->tinted;
            // A burning lamp's texture: San Andreas's lights-on texture brightened (VehicleLights::Glowing), made once.
            auto& glowing = built->textures->glowing;
            const auto glow = [&](std::int32_t a_texture) -> RE::NiSourceTexture* {
                auto& out = glowing[a_texture];
                if (!out) {
                    const auto&               t = built->model.textures[a_texture];
                    std::vector<std::uint8_t> pixels(t.rgba, t.rgba + static_cast<std::size_t>(t.width) * t.height * 4);
                    VehicleLights::Glowing(pixels.data(), static_cast<std::size_t>(t.width) * t.height);
                    out = MakeTexture(t.width, t.height, pixels.data(), std::format("AhShitRim\\{:08X}\\{}\\glowing", a_id, a_texture));
                }
                return out;
            };
            const auto tint = [&](std::int32_t a_texture, const std::uint8_t (&a_color)[4], bool a_roll) -> RE::NiSourceTexture* {
                const std::uint32_t rgb = a_color[0] | (a_color[1] << 8) | (a_color[2] << 16);
                if ((rgb == 0xFFFFFF && a_roll == roll) || !textures[a_texture]) {
                    return textures[a_texture];
                }
                auto& out = tinted[{ a_texture, rgb, a_roll }];
                if (!out) {
                    const auto&               t = built->model.textures[a_texture];
                    std::vector<std::uint8_t> pixels(t.rgba, t.rgba + static_cast<std::size_t>(t.width) * t.height * 4);
                    if (rgb != 0xFFFFFF) {
                        for (std::size_t p = 0; p < pixels.size(); p += 4) {
                            for (int c = 0; c < 3; c++) {
                                pixels[p + c] = static_cast<std::uint8_t>((pixels[p + c] * a_color[c] + 127) / 255);
                            }
                        }
                    }
                    if (a_roll) {
                        Albedo::ToSkyrim(pixels.data(), pixels.size() / 4, state.albedo);
                    }
                    out = MakeTexture(t.width, t.height, pixels.data(), std::format("AhShitRim\\{:08X}\\{}\\{:06X}{}", a_id, a_texture, rgb, a_roll ? "r" : ""));
                }
                return out;
            };
            // A mesh with no texture in its colour, one pixel each colour (a rolled one's white too: Skyrim's own white
            // texture is full white).
            auto& colours = built->textures->colours;
            const auto colour = [&](const std::uint8_t (&a_color)[4], bool a_roll) -> RE::NiSourceTexture* {
                const std::uint32_t rgb = a_color[0] | (a_color[1] << 8) | (a_color[2] << 16);
                if (rgb == 0xFFFFFF && !a_roll) {
                    return nullptr;
                }
                auto& out = colours[rgb | (a_roll ? 0x1000000u : 0u)];
                if (!out) {
                    std::uint8_t pixel[4] = { a_color[0], a_color[1], a_color[2], 255 };
                    if (a_roll) {
                        Albedo::ToSkyrim(pixel, 1, state.albedo);
                    }
                    out = MakeTexture(1, 1, pixel, std::format("AhShitRim\\{:08X}\\color{:06X}{}", a_id, rgb, a_roll ? "r" : ""));
                }
                return out;
            };
            built->node.reset(RE::NiNode::Create(static_cast<std::uint16_t>(built->model.meshes.size())));
            built->node->name = built->model.kind == Protocol::kSkinModelVehicle ? "AhShitRimVehicle" : built->model.kind == Protocol::kSkinModelWeapon ? "AhShitRimWeapon" : "AhShitRimCJ";
            std::uint32_t vertices = 0, triangles = 0, twins = 0, oneSided = 0;
            for (std::uint32_t m = 0; m < built->model.meshes.size(); m++) {
                const auto& mesh = built->model.meshes[m];
                const bool  rollMesh = roll && VehicleLights::LampOfMesh(mesh.flags) == 0;
                RE::NiSourceTexture* diffuse = mesh.texture >= 0 ? tint(mesh.texture, mesh.color, rollMesh) : colour(mesh.color, rollMesh);
                const auto meshTwins = SkinModel::Twins(mesh);
                const bool single = SkinModel::OneSided(mesh);
                Shape      shape;
                if (!MakeShape(*built, m, diffuse, !single, shape)) {
                    continue;
                }
                if (shape.lampShader && mesh.litTexture >= 0 && mesh.litTexture < static_cast<std::int32_t>(textures.size()) && textures[mesh.litTexture]) {
                    shape.offTexture = diffuse;
                    shape.onTexture = glow(mesh.litTexture);
                }
                if (shape.lampShader) {
                    SKSE::log::info("model view: {}'s {} lamp found: mesh {} ({} vertices, alpha {:.2f}){}", built->model.name,
                        VehicleLights::LampName(shape.lamp), m, mesh.vertexCount, shape.offAlpha,
                        shape.onTexture ? ", San Andreas's lights-on texture brightened for it" : ", no lights-on texture");
                }
                twins += meshTwins;
                oneSided += single ? 1 : 0;
                built->node->AttachChild(shape.shape.get(), true);
                vertices += mesh.vertexCount;
                triangles += mesh.indexCount / 3;
                built->shapes.push_back(std::move(shape));
            }
            if (built->model.kind == Protocol::kSkinModelVehicle) {
                int lamps = 0, litTextures = 0;
                for (const auto& shape : built->shapes) {
                    lamps += shape.lampShader ? 1 : 0;
                    litTextures += shape.onTexture ? 1 : 0;
                }
                SKSE::log::info("model view: {} has {} lamp shapes, {} with San Andreas's lights-on texture", built->model.name, lamps, litTextures);
            }
            built->node->SetAppCulled(true);
            const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            SKSE::log::info("model view: model {:08X} {} built in {:.1f} ms: {} shapes ({} one-sided, {} twin triangles), {} vertices, {} triangles, {} textures ({} tinted), {} bones ({} bytes{})",
                a_id, built->model.name, ms, built->shapes.size(), oneSided, twins, vertices, triangles, textures.size(), tinted.size(), built->model.boneIds.size(),
                a_blob->size(), a_like ? ", its textures shared" : "");
            state.models[a_id] = std::move(built);
        }

        // The node the player's own 3D hangs in (the loaded cells' actor node, at world origin), so
        // CJ is lit and culled like the world around him (PerkeleRim's VehicleView).
        RE::NiNode* Scene()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* root = player ? player->Get3D() : nullptr;
            if (root && root->parent) {
                return root->parent;
            }
            return RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0];
        }

        W32::ID3D11DeviceContext* Context()
        {
            if (!state.context) {
                if (auto* device = RE::BSGraphics::Renderer::GetDevice()) {
                    device->GetImmediateContext(&state.context);  // kept for good
                }
            }
            return state.context;
        }
    }

    void OnChunk(const std::uint8_t* a_payload, std::uint32_t a_size)
    {
        switch (state.assembler.Add(a_payload, a_size)) {
        case SkinModel::Assembler::Result::Partial:
            state.dropLogged = false;
            return;
        case SkinModel::Assembler::Result::Dropped:
            if (!state.dropLogged) {
                state.dropLogged = true;
                SKSE::log::warn("model view: model chunk out of order or malformed ({} bytes), model dropped", a_size);
            }
            return;
        case SkinModel::Assembler::Result::Complete:
            break;
        }
        if (state.models.contains(state.assembler.Id())) {
            SKSE::log::info("model view: model {:08X} received again, already built", state.assembler.Id());
            return;
        }
        Build(state.assembler.Id(), std::make_shared<const std::vector<std::uint8_t>>(state.assembler.Blob()), true);
    }

    bool AddModel(std::uint32_t a_id, const std::vector<std::uint8_t>& a_blob)
    {
        if (state.models.contains(a_id)) {
            return false;
        }
        Build(a_id, std::make_shared<const std::vector<std::uint8_t>>(a_blob), false);
        return Find(a_id) != nullptr;
    }

    bool AddCopy(std::uint32_t a_of, std::uint32_t a_id)
    {
        if (state.models.contains(a_id)) {
            return Find(a_id) != nullptr;
        }
        const auto* of = Find(a_of);
        if (!of) {
            return false;
        }
        Build(a_id, of->blob, of->sentBySanAndreas, of);
        return Find(a_id) != nullptr;
    }

    Counts DebugCounts()
    {
        Counts counts;
        counts.models = state.models.size();
        counts.textures = state.textures.size();
        for (const auto& texture : state.textures) {
            counts.textureBytes += static_cast<std::size_t>(texture->rendererTexture->width) * texture->rendererTexture->height * 4;
        }
        return counts;
    }

    bool Has(std::uint32_t a_model)
    {
        return Find(a_model) != nullptr;
    }

    RE::NiNode* Node(std::uint32_t a_model)
    {
        auto* built = Find(a_model);
        return built && built->shown ? built->node.get() : nullptr;
    }

    bool Show(const Protocol::BodyState& a_pose, const RE::NiPoint3& a_origin, float a_scale)
    {
        auto* built = Find(a_pose.model);
        auto* context = Context();
        if (!built || a_pose.boneCount != built->model.boneIds.size() || !context) {
            return false;
        }
        auto* scene = Scene();
        if (scene && built->node->parent != scene) {
            if (built->node->parent) {
                built->node->parent->DetachChild(built->node.get());
            }
            scene->AttachChild(built->node.get(), true);
            SKSE::log::info("model view: {} {:08X} attached under {}", built->model.name, built->id, scene->name.c_str());
        }

        // Skinned again only when the bones moved or a part showed or hid: a parked vehicle costs nothing.
        // A hidden part (v19: a damaged part's whole version, a rotor standing or spinning) collapses onto its joint.
        const std::size_t boneBytes = a_pose.boneCount * sizeof(Protocol::BodyBone);
        if (built->posed.size() != a_pose.boneCount || built->posedHidden != a_pose.hiddenParts ||
            std::memcmp(built->posed.data(), a_pose.bones, boneBytes) != 0) {
            built->posed.assign(a_pose.bones, a_pose.bones + a_pose.boneCount);
            built->posedHidden = a_pose.hiddenParts;
            state.bones.resize(a_pose.boneCount);
            for (std::uint32_t i = 0; i < a_pose.boneCount; i++) {
                state.bones[i] = Body::Hidden(a_pose.hiddenParts, i) ? Body::Collapsed(a_pose.bones[i]) : Body::ToMatrix(a_pose.bones[i]);
            }
            for (auto& shape : built->shapes) {
                const auto& mesh = built->model.meshes[shape.mesh];
                for (std::uint32_t i = 0; i < mesh.vertexCount; i++) {
                    Body::Vec3 position, normal;
                    Body::Skin(state.bones.data(), a_pose.boneCount, mesh.Vertex(i), position, normal);
                    Pack(shape.vertices.data() + static_cast<std::size_t>(i) * kStride, position, normal);
                }
                W32::D3D11_MAPPED_SUBRESOURCE mapped{};
                if (!W32::SUCCESS(context->Map(shape.buffer, 0, W32::D3D11_MAP_WRITE_DISCARD, 0, &mapped)) || !mapped.data) {
                    if (!state.mapFailLogged) {
                        state.mapFailLogged = true;
                        SKSE::log::warn("model view: could not map a vertex buffer of {}", built->model.name);
                    }
                    built->posed.clear();  // try again next frame
                    continue;
                }
                std::memcpy(mapped.data, shape.vertices.data(), shape.vertices.size());
                context->Unmap(shape.buffer, 0);
            }
        }

        // The lamps burning glow (v36), a tail lamp brighter while braking, on a wreck none.
        auto lights = a_pose.lights;
        if ((a_pose.flags & Protocol::kBodyWrecked) != 0) {
            lights.lit = 0;
        }
        for (auto& shape : built->shapes) {
            if (shape.lampShader) {
                const float glow = VehicleLights::LampGlowOf(shape.lamp, lights, state.lampTuning);
                const bool  on = (shape.lamp & lights.lit) != 0;
                shape.lampShader->emissiveMult = glow;
                if (on != shape.lit) {
                    auto* material = static_cast<RE::BSLightingShaderMaterialBase*>(shape.lampShader->material);
                    const bool swap = shape.onTexture && shape.offTexture;
                    if (swap) {
                        material->diffuseTexture = RE::NiPointer<RE::NiSourceTexture>(on ? shape.onTexture : shape.offTexture);
                    }
                    material->materialAlpha = on ? 1.0f : shape.offAlpha;
                    if (built->lampLogs < 16) {
                        built->lampLogs++;
                        SKSE::log::info("model view: {}'s {} lamp {}: {}, glow {:.1f}, alpha {:.2f}", built->model.name, VehicleLights::LampName(shape.lamp),
                            on ? "lit" : "out", swap ? (on ? "brightened lights-on texture swapped in" : "unlit texture back") : "no texture to swap", glow,
                            material->materialAlpha);
                    }
                }
                shape.lit = on;
            }
        }

        built->node->local.translate = a_origin;
        built->node->local.rotate = RE::NiMatrix3();
        built->node->local.scale = a_scale;
        RE::NiUpdateData update{};
        built->node->Update(update);
        built->shownFrame = state.frame;
        if (!built->shown) {
            built->shown = true;
            built->node->SetAppCulled(false);
            SKSE::log::info("model view: {} {:08X} shown", built->model.name, built->id);
        }
        return true;
    }

    void SetLampTuning(const VehicleLights::Tuning& a_tuning)
    {
        state.lampTuning = a_tuning;
    }

    std::string NameOf(std::uint32_t a_model)
    {
        const auto found = state.models.find(a_model);
        return found != state.models.end() ? found->second->model.name : std::string("a model");
    }

    int DebugBoneIndex(std::uint32_t a_model, std::uint32_t a_boneId)
    {
        auto* built = Find(a_model);
        if (!built) {
            return -1;
        }
        const auto& ids = built->model.boneIds;
        const auto  found = std::find(ids.begin(), ids.end(), a_boneId);
        return found == ids.end() ? -1 : static_cast<int>(found - ids.begin());
    }

    bool DebugPosed(std::uint32_t a_model, std::vector<RE::NiPoint3>& a_out)
    {
        auto* built = Find(a_model);
        if (!built || !built->shown || built->posed.size() != built->model.boneIds.size()) {
            return false;
        }
        std::vector<Body::Matrix34> bones(built->posed.size());
        for (std::size_t i = 0; i < bones.size(); i++) {
            bones[i] = Body::Hidden(built->posedHidden, static_cast<std::uint32_t>(i)) ? Body::Collapsed(built->posed[i]) : Body::ToMatrix(built->posed[i]);
        }
        a_out.clear();
        for (const auto& shape : built->shapes) {
            const auto& mesh = built->model.meshes[shape.mesh];
            for (std::uint32_t i = 0; i < mesh.vertexCount; i++) {
                Body::Vec3 position, normal;
                Body::Skin(bones.data(), static_cast<std::uint32_t>(bones.size()), mesh.Vertex(i), position, normal);
                a_out.emplace_back(position.x, position.y, position.z);
            }
        }
        return true;
    }

    bool DebugLampCentre(std::uint32_t a_model, std::uint8_t a_lamp, RE::NiPoint3& a_out)
    {
        auto* built = Find(a_model);
        if (!built || !built->shown || built->posed.size() != built->model.boneIds.size()) {
            return false;
        }
        std::vector<Body::Matrix34> bones(built->posed.size());
        for (std::size_t i = 0; i < bones.size(); i++) {
            bones[i] = Body::Hidden(built->posedHidden, static_cast<std::uint32_t>(i)) ? Body::Collapsed(built->posed[i]) : Body::ToMatrix(built->posed[i]);
        }
        RE::NiPoint3  sum;
        std::uint32_t count = 0;
        for (const auto& shape : built->shapes) {
            if (shape.lamp != a_lamp) {
                continue;
            }
            const auto& mesh = built->model.meshes[shape.mesh];
            for (std::uint32_t i = 0; i < mesh.vertexCount; i++) {
                Body::Vec3 position, normal;
                Body::Skin(bones.data(), static_cast<std::uint32_t>(bones.size()), mesh.Vertex(i), position, normal);
                sum += RE::NiPoint3(position.x, position.y, position.z);
                count++;
            }
        }
        if (count == 0) {
            return false;
        }
        a_out = built->node->world.translate + sum / static_cast<float>(count);
        return true;
    }

    bool DebugBoneAt(std::uint32_t a_model, std::uint32_t a_bone, RE::NiPoint3& a_out)
    {
        auto* built = Find(a_model);
        if (!built || !built->shown || a_bone >= built->posed.size() || Body::Hidden(built->posedHidden, a_bone)) {
            return false;
        }
        const auto& t = built->posed[a_bone].translation;
        a_out = built->node->world.translate + RE::NiPoint3(t[0], t[1], t[2]);
        return true;
    }

    void EndFrame()
    {
        for (auto& [id, built] : state.models) {
            if (built->shown && built->shownFrame != state.frame) {
                built->shown = false;
                built->node->SetAppCulled(true);
                SKSE::log::info("model view: {} {:08X} hidden", built->model.name, id);
            }
        }
        state.frame++;
    }

    bool DebugWorld(std::uint32_t a_model, RE::NiPoint3& a_at, RE::NiPoint3& a_parent)
    {
        const auto* built = Find(a_model);
        if (!built || !built->shown || !built->node) {
            return false;
        }
        a_at = built->node->world.translate;
        a_parent = built->node->parent ? built->node->parent->world.translate : RE::NiPoint3();
        return true;
    }

    void HideAll()
    {
        state.frame++;  // nothing was shown this frame
        EndFrame();
    }
}
