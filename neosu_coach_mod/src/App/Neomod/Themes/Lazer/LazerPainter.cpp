#include "Themes/Lazer/LazerPainter.h"

#include "Environment.h"
#include "Hashing.h"
#include "Paths.h"
#include "ResourceManager.h"

namespace Lazer::Draw {

Color faded(Color color, f32 alpha) {
    return color.setA(static_cast<u8>(std::clamp(color.Af() * alpha, 0.f, 1.f) * 255.f + .5f));
}

Color mix(Color a, Color b, f32 t) {
    const auto channel = [t](f32 x, f32 y) {
        const f32 linear = std::lerp(std::pow(x, 2.2f), std::pow(y, 2.2f), t);
        return static_cast<u8>(std::pow(std::clamp(linear, 0.f, 1.f), 1.f / 2.2f) * 255.f + .5f);
    };
    return rgba(channel(a.Rf(), b.Rf()), channel(a.Gf(), b.Gf()), channel(a.Bf(), b.Bf()),
                static_cast<u8>(std::lerp(a.Af(), b.Af(), t) * 255.f + .5f));
}

const Image *material(std::string_view name) {
    static Hash::unstable_stringmap<const Image *> cache;
    if(const auto it = cache.find(name); it != cache.end()) {
        return it->second;
    }
    const std::string nameStr(name);
    const std::string resourceName = "LAZER_RESULTS_" + nameStr;
    const Image *img = resourceManager->getImage(resourceName);
    if(!img) img = resourceManager->loadImage(nameStr + ".png", resourceName, true);
    if(img) cache.emplace(nameStr, img);
    return img;
}

const Image *icon(std::string_view name) {
    static Hash::unstable_stringmap<const Image *> iconCache;
    if(const auto it = iconCache.find(name); it != iconCache.end()) {
        return it->second;
    }
    const Image *img = material(fmt::format("lazer_results/{}", name));
    if(img) iconCache.emplace(std::string(name), img);
    return img;
}

const ModLook *modLook(std::string_view name) {
    // in the order they are listed: by type, then by name
    static constexpr std::array<ModLook, 22> LOOKS{{
        {"EZ", "mod-easy", LIME1},
        {"HT", "mod-half-time", LIME1},
        {"NF", "mod-no-fail", LIME1},
        {"DT", "mod-double-time", RED1},
        {"FL", "mod-flashlight", RED1},
        {"HD", "mod-hidden", RED1},
        {"HR", "mod-hard-rock", RED1},
        {"NC", "mod-nightcore", RED1},
        {"PF", "mod-perfect", RED1},
        {"SD", "mod-sudden-death", RED1},
        {"CL", "mod-classic", PURPLE1},
        {"Mirror", "mod-mirror", PURPLE1},
        {"1K", "mod-single-tap", PURPLE1},
        {"Target", "mod-target-practice", PURPLE1},
        {"AP", "mod-autopilot", BLUE1},
        {"AT", "mod-autoplay", BLUE1},
        {"Relax", "mod-relax", BLUE1},
        {"SO", "mod-spun-out", BLUE1},
        {"FR", "mod-freeze-frame", PINK1},
        {"TC", "mod-traceable", PINK1},
        {"v2", "mod-score-v2", YELLOW},
        {"TD", "mod-touch-device", YELLOW},
    }};
    for(const ModLook &look : LOOKS) {
        if(look.name == name) return &look;
    }
    return nullptr;
}

f32 fontScale(McFont *font, f32 size) {
    struct Entry {
        const McFont *font{nullptr};
        f32 height{0.f};
        f32 capital{0.f};
    };
    static std::array<Entry, 8> cache{};
    const f32 h = font->getHeight();
    for(const Entry &e : cache) {
        if(e.font == font && e.height == h) return size * .56f / e.capital;
    }
    const auto ink = font->getStringInkBounds("H");
    const f32 capital = std::max(1.f, ink ? ink->bottom - ink->top : h * .7f);
    for(Entry &e : cache) {
        if(e.font == nullptr || e.font == font) {
            e = {.font = font, .height = h, .capital = capital};
            break;
        }
    }
    return size * .56f / capital;
}

f32 fontSqueeze(McFont *font) {
    static const bool torus = Environment::fileExists(Mc::Paths::fonts() + "/Torus-Regular.otf");
    if(!torus) return 1.f;
    return font == osu->getLazerFontBold() ? .988f : .95f;
}

}  // namespace Lazer::Draw
