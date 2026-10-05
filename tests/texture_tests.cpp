#include "texture_tests.h"

#include "converter/gltf/texture_array.h"
#include "core/json.h"
#include "game/texture_types.h"
#include "model/gltf_document.h"
#include "test_support.h"
#include "texture/cache_key.h"
#include "texture/dds_file.h"
#include "texture/image_uses.h"
#include "texture/texture_settings.h"
#include "ui/texture_sets.h"

#include <cstdio>
#include <vector>

namespace tests {
namespace {

std::vector<uint8_t> Bytes(const std::string& text) {
    return std::vector<uint8_t>(text.begin(), text.end());
}

std::string Hash(const std::string& file) {
    return texture::ContentHash(reinterpret_cast<const uint8_t*>(file.data()), file.size());
}

texture::DdsFit Fit(const std::string& dds, const std::string& png, texture::BlockFormat format,
                    bool mipmaps) {
    texture::BlockImage image;
    return texture::FitDds(Bytes(dds), Bytes(png), Hash(png), format, mipmaps, image);
}

void TestRecordedSource() {
    const std::string png = TestPng(8, 8);
    const std::string dds = TestDds(8, 8, true, Hash(png));
    texture::BlockImage image;
    Check(texture::ReadDds(reinterpret_cast<const uint8_t*>(dds.data()), dds.size(), image) &&
              image.source == Hash(png) && image.levels.size() == 4,
          "a DDS records the SHA-256 of its PNG in its header");
    const std::string plain = TestDds(8, 8, true, "");
    Check(texture::ReadDds(reinterpret_cast<const uint8_t*>(plain.data()), plain.size(), image) &&
              image.source.empty(),
          "a DDS without the tag records no PNG");
}

void TestFit() {
    using texture::BlockFormat;
    using texture::DdsFit;
    const std::string png = TestPng(8, 8);
    const std::string dds = TestDds(8, 8, true, Hash(png));
    Check(Fit(dds, png, BlockFormat::kBc1, true) == DdsFit::kUsable,
          "the loader takes a DDS made from its PNG");
    Check(Fit(dds, png + "edited", BlockFormat::kBc1, true) == DdsFit::kOtherSource,
          "an edited PNG wins over its DDS");
    Check(Fit(TestDds(8, 8, true, ""), png, BlockFormat::kBc1, true) == DdsFit::kOtherSource,
          "a DDS that records no PNG is not taken");
    const std::string big = TestPng(16, 16);
    Check(Fit(TestDds(8, 8, true, Hash(big)), big, BlockFormat::kBc1, true) == DdsFit::kOtherSize,
          "a DDS of another size is not taken");
    Check(Fit(dds, png, BlockFormat::kBc3, true) == DdsFit::kOtherFormat,
          "a DDS in another format than the hints is not taken");
    Check(Fit(dds, png, BlockFormat::kBc1, false) == DdsFit::kOtherLevels,
          "a DDS with mip levels is not taken when the hints ask for none");
    Check(Fit("DDS ", png, BlockFormat::kBc1, true) == DdsFit::kUnreadable,
          "a truncated DDS is not taken");
}

// Image 1 is the DDS of image 0; image 2 is named only by the env map.
constexpr char kLinkedGlb[] = R"({
  "asset": {"version": "2.0"},
  "extensionsUsed": ["MSFT_texture_dds"],
  "images": [{"name": "skin", "uri": "skin.png"}, {"name": "skin.dds", "uri": "skin.dds"},
             {"name": "env", "uri": "env.png"}],
  "textures": [{"source": 0, "extensions": {"MSFT_texture_dds": {"source": 1}}}],
  "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}},
                 "extras": {"gtasa": {"envMap": {"texture": "env"},
                                      "textureHints": {"baseColor": {"compression": "bc1",
                                                                     "mipmaps": false}}}}}]
})";

void TestGlbLinks() {
    const std::wstring directory = TemporaryDirectory(L"texture_links");
    WriteFile(directory + L"\\linked.glb", MakeGlb(kLinkedGlb));
    model::GltfDocument document;
    std::string error;
    Check(document.Load(directory + L"\\linked.glb", error), "DDS glb loads: " + error);
    if (!error.empty()) {
        return;
    }
    const cgltf_data& data = document.data();
    Check(document.Dds(&data.images[0]) == &data.images[1] && document.IsDds(&data.images[1]) &&
              !document.IsDds(&data.images[0]) && document.Dds(&data.images[2]) == nullptr,
          "MSFT_texture_dds links the DDS image to its PNG");
    Check(texture::ReferencedImage(document, "skin.dds") < 0 &&
              texture::ReferencedImage(document, "env") == 2,
          "extras references never name a DDS image");
    const std::vector<texture::ImageUse> uses = texture::CollectUses(document);
    Check(uses[0].used && uses[0].hint.compression == "bc1" && !uses[0].hint.mipmaps &&
              !uses[1].used && uses[2].used,
          "texture hints go to the PNG, never to its DDS");
}

// The glTF JSON as cgltf writes it, with extensionsUsed at the end.
constexpr char kWrittenJson[] = "{\n  \"asset\": {\n    \"version\": \"2.0\"\n  },\n"
                                "  \"extensionsUsed\": [\n    \"KHR_lights_punctual\"\n  ]\n}\n";

void TestTextureArray() {
    gltf::Document document;
    gltf::Image png;
    png.uri = "skin.png";
    png.dds = 1;
    gltf::Image dds;
    dds.uri = "skin.dds";
    dds.isDds = true;
    gltf::Image env;
    env.uri = "env.png";
    env.dds = 3;
    document.images = {png, dds, env, dds};
    document.textures = {gltf::Texture{0, 0}};
    std::string json = kWrittenJson;
    std::string error;
    core::JsonValue root;
    Check(gltf::AddTextureArray(document, json, error) &&
              core::ParseJson(json.data(), json.size(), root, error),
          "the textures array keeps the JSON valid: " + error);
    const core::JsonValue* textures = root.Find("textures");
    const core::JsonValue* used = root.Find("extensionsUsed");
    Check(textures && textures->Items().size() == 2 && used && used->Items().size() == 2,
          "every texture, a texture for the DDS of an unsampled image, and the extension");
    if (textures && textures->Items().size() == 2) {
        const core::JsonValue* first = textures->Items()[0].Find("extensions");
        const core::JsonValue* link = first ? first->Find("MSFT_texture_dds") : nullptr;
        Check(link && link->NumberOr("source", -1) == 1 &&
                  textures->Items()[0].NumberOr("sampler", -1) == 0 &&
                  textures->Items()[1].NumberOr("source", -1) == 2,
              "the textures name their DDS images");
    }
    std::string plain = "{\n  \"asset\": {\n    \"version\": \"2.0\"\n  }\n}\n";
    document.images = {env};
    document.images[0].dds = -1;
    document.textures = {gltf::Texture{0, -1}};
    Check(gltf::AddTextureArray(document, plain, error) &&
              core::ParseJson(plain.data(), plain.size(), root, error) &&
              !root.Find("extensionsUsed") && root.Find("textures"),
          "textures without DDS add no extension: " + error);
}

// RwD3D9SetTexture samples mode 4 linear within a level and point between
// levels, mode 5 the other way round (format.md 5.8).
void TestFilterModes() {
    cgltf_sampler sampler = {};
    const model::TextureHint hint;
    sampler.min_filter = cgltf_filter_type_linear_mipmap_nearest;
    Check(texture::HintedSampling(&sampler, hint).filter == game::kFilterMipLinear,
          "LINEAR_MIPMAP_NEAREST is RW filter mode 4");
    sampler.min_filter = cgltf_filter_type_nearest_mipmap_linear;
    Check(texture::HintedSampling(&sampler, hint).filter == game::kFilterLinearMipNearest,
          "NEAREST_MIPMAP_LINEAR is RW filter mode 5");
    bool roundTrip = true;
    for (const game::FilterSampling& mode : game::kFilterSamplings) {
        sampler.min_filter = static_cast<cgltf_filter_type>(mode.gltfMinFilter);
        roundTrip = roundTrip && texture::HintedSampling(&sampler, hint).filter == mode.mode;
        const bool pointMinFilter = mode.gltfMinFilter == game::kGltfNearest ||
                                    mode.gltfMinFilter == game::kGltfNearestMipmapNearest ||
                                    mode.gltfMinFilter == game::kGltfNearestMipmapLinear;
        roundTrip = roundTrip && pointMinFilter == mode.point;
    }
    Check(roundTrip, "every RW filter mode reads back from its glTF minFilter");
}

// format.md 13.3: an image no material samples takes its settings from the
// asset data's textures, named without regard to case.
void TestUnusedImages() {
    const std::wstring path = TemporaryDirectory(L"unused_images") + L"\\icons.glb";
    WriteFile(path, MakeGlb(R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"scene":0,)"
                            R"("nodes":[{"extras":{"gtasa":{"role":"root","textures":)"
                            R"({"ICON":{"filter":"nearest","mipmaps":false,)"
                            R"("compression":"none"}}}}}],)"
                            R"("images":[{"name":"base","uri":"base.png"},)"
                            R"({"name":"icon","uri":"icon.png"},{"name":"plain","uri":"p.png"},)"
                            R"({"name":"env","uri":"env.png"},{"name":"spec","uri":"spec.png"},)"
                            R"({"name":"dual","uri":"dual.png"}],)"
                            R"("textures":[{"source":0}],)"
                            R"("materials":[{"pbrMetallicRoughness":)"
                            R"({"baseColorTexture":{"index":0}},"extras":{"gtasa":)"
                            R"({"envMap":{"mode":"wave","texture":"../textures/x/env.png"},)"
                            R"("specular":{"factor":0.5,"texture":"spec"}}}},)"
                            R"({"extras":{"gtasa":{"dualTexture":)"
                            R"({"sourceBlend":5,"destinationBlend":6,"texture":"dual.png"}}}}]})"));
    model::GltfDocument document;
    std::string error;
    Check(document.Load(path, error), "the glb loads: " + error);
    const std::vector<texture::ImageUse> uses = texture::CollectUses(document);
    Check(uses.size() == 6 && uses[0].used && !uses[1].used && !uses[2].used,
          "the base image is sampled, the others no material names are not");
    Check(uses.size() == 6 && !uses[3].used && uses[4].used && uses[5].used,
          "an extras name takes the image of that name, a uri only the image of that file");
    Check(uses.size() == 6 && uses[1].hint.compression == "none" &&
              uses[1].hint.explicitCompression && !uses[1].hint.mipmaps &&
              uses[1].sampling.exact && uses[1].sampling.filter == game::kFilterNearest,
          "the unused image takes its textures entry");
    Check(uses.size() == 6 && uses[2].hint.compression == "auto" && uses[2].hint.mipmaps &&
              !uses[2].sampling.exact,
          "an unused image without an entry keeps the defaults");
}

void TestTextureSetDds() {
    const std::wstring directory = TemporaryDirectory(L"texture_set_dds");
    WriteFile(directory + L"\\asset.json",
              R"({"type":"textureSet","legacyTxd":"models/hud.txd"})");
    const std::string png = TestPng(8, 8);
    WriteFile(directory + L"\\radar.png", png);
    WriteFile(directory + L"\\radar.dds", TestDds(8, 8, false, Hash(png)));
    WriteFile(directory + L"\\plain.png", png);
    ui::TextureSet set;
    std::string error;
    Check(ui::ReadTextureSet(directory, "ui/hud", set, error) && set.files.size() == 2,
          "a texture folder with a DDS reads: " + error);
    for (const ui::TextureFile& file : set.files) {
        Check((file.name == "radar") == !file.ddsPath.empty() &&
                  (file.ddsPath.empty() || file.ddsSize > 0),
              "the scan finds the DDS next to " + file.name + ".png");
    }
}

}  // namespace

std::string TestPng(uint32_t width, uint32_t height) {
    std::string png = "\x89PNG\r\n\x1A\n";
    png.append("\0\0\0\x0DIHDR", 8);
    for (const uint32_t value : {width, height}) {
        for (int shift = 24; shift >= 0; shift -= 8) {
            png.push_back(static_cast<char>(value >> shift & 0xFF));
        }
    }
    // 8-bit RGB, then a CRC and IEND the header readers do not check.
    png.append("\x08\x02\0\0\0", 5);
    png.append("\0\0\0\0\0\0\0\0IEND\0\0\0\0", 16);
    return png;
}

std::string TestDds(uint32_t width, uint32_t height, bool mipmaps, const std::string& source) {
    texture::BlockImage image;
    image.width = static_cast<int>(width);
    image.height = static_cast<int>(height);
    image.source = source;
    uint32_t w = width;
    uint32_t h = height;
    for (;;) {
        image.levels.emplace_back(
            texture::BlockLevelSize(image.format, static_cast<int>(w), static_cast<int>(h)),
            static_cast<uint8_t>(image.levels.size() + 1));
        if (!mipmaps || (w == 1 && h == 1)) {
            break;
        }
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    const std::vector<uint8_t> bytes = texture::WriteDds(image);
    return std::string(bytes.begin(), bytes.end());
}

void RunTextureTests() {
    std::printf("texture\n");
    TestRecordedSource();
    TestFit();
    TestGlbLinks();
    TestTextureArray();
    TestFilterModes();
    TestUnusedImages();
    TestTextureSetDds();
}

}  // namespace tests
