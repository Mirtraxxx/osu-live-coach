#pragma once
// Drawing pieces shared by the lazer screens: anti-aliased meshes, a painter which draws in osu!lazer units, and the
// loading of its materials.

#include "Themes/Lazer/LazerSongSelectStyle.h"

#include "Color.h"
#include "Font.h"
#include "Graphics.h"
#include "Image.h"
#include "Matrices.h"
#include "Osu.h"
#include "VertexArrayObject.h"
#include "types.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace Lazer::Draw {

constexpr Color RED1 = rgb(0xff6666);
constexpr Color LIME1 = rgb(0xb2ff66);
constexpr Color GREEN1 = rgb(0x66ff73);
constexpr Color BLUE1 = rgb(0x66ccff);
constexpr Color PINK1 = rgb(0xff66ab);
constexpr Color PURPLE1 = rgb(0x8c66ff);
constexpr Color DARK_ORANGE1 = rgb(0xff9966);
constexpr Color ORANGE1 = rgb(0xffd966);
constexpr Color YELLOW = rgb(0xffcc22);

[[nodiscard]] Color faded(Color color, f32 alpha);

// osu!framework blends colours in linear space
[[nodiscard]] Color mix(Color a, Color b, f32 t);

// an image of the materials folder, loaded on first use
[[nodiscard]] const Image *material(std::string_view name);
// one of materials/lazer_results
[[nodiscard]] const Image *icon(std::string_view name);

struct ModLook {
    std::string_view name;
    std::string_view icon;
    Color colour;
};

// null for a mod without an icon
[[nodiscard]] const ModLook *modLook(std::string_view name);

// Lazer's sizes are of the line, whose capitals take .56 of it
[[nodiscard]] f32 fontScale(McFont *font, f32 size);
// the engine rounds the width of every letter of Torus up, which osu!lazer doesn't
[[nodiscard]] f32 fontSqueeze(McFont *font);

// Pushes "scaled, then moved to pos" for text and icons, within whatever moves the caller. g->scale() and g->translate()
// apply after that instead, which scales an outer slide along. Undone by g->popTransform().
inline void pushPlaced(f32 sx, f32 sy, vec2 pos) {
    Matrix4 placed;
    placed.scale(sx, sy, 1.f);
    placed.translate(pos.x, pos.y, 0.f);
    g->pushTransform();
    g->setWorldMatrixMul(placed);
}

// anti-aliased shapes in screen pixels, drawn together
class Mesh {
   public:
    void add(vec2 p, Color color) {
        this->points.push_back(p);
        this->pointColours.push_back(color);
    }
    void triangle(vec2 a, vec2 b, vec2 c, Color color) {
        this->add(a, color);
        this->add(b, color);
        this->add(c, color);
    }
    void quad(vec2 a, Color ca, vec2 b, Color cb, vec2 c, Color cc, vec2 d, Color cd) {
        this->add(a, ca);
        this->add(b, cb);
        this->add(c, cc);
        this->add(a, ca);
        this->add(c, cc);
        this->add(d, cd);
    }
    void line(vec2 a, vec2 b, f32 thickness, Color ca, Color cb) {
        const vec2 d = b - a;
        const f32 length = std::hypot(d.x, d.y);
        if(length < .01f) return;
        const vec2 n{-d.y / length, d.x / length};
        const vec2 in = n * std::max(0.f, thickness * .5f - .5f), out = n * (thickness * .5f + .5f);
        const Color fa = faded(ca, 0.f), fb = faded(cb, 0.f);
        this->quad(a - in, ca, b - in, cb, b + in, cb, a + in, ca);
        this->quad(a - out, fa, b - out, fb, b - in, cb, a - in, ca);
        this->quad(a + in, ca, b + in, cb, b + out, fb, a + out, fa);
    }
    // angles clockwise from the top
    void arc(vec2 center, f32 inner, f32 outer, f32 from, f32 to, Color color, int segments) {
        // the edges are half a pixel to either side
        outer = std::max(0.f, outer - .5f);
        if(inner > 0.f) inner = std::min(inner + .5f, outer);
        const Color clear = faded(color, 0.f);
        const auto at = [center](f32 angle, f32 radius) {
            return center + vec2{std::sin(angle), -std::cos(angle)} * radius;
        };
        for(int i = 0; i < segments; ++i) {
            const f32 a = std::lerp(from, to, (f32)i / segments), b = std::lerp(from, to, (f32)(i + 1) / segments);
            if(inner > 0.f) {
                this->quad(at(a, inner), color, at(a, outer), color, at(b, outer), color, at(b, inner), color);
                this->quad(at(a, inner - 1.f), clear, at(a, inner), color, at(b, inner), color, at(b, inner - 1.f),
                           clear);
            } else {
                this->triangle(center, at(a, outer), at(b, outer), color);
            }
            this->quad(at(a, outer), color, at(a, outer + 1.f), clear, at(b, outer + 1.f), clear, at(b, outer), color);
        }
    }
    void disc(vec2 center, f32 radius, Color color, int segments) {
        this->arc(center, 0.f, radius, 0.f, 2.f * PI_F, color, segments);
    }
    // keeps the room for the next shapes
    void clear() {
        this->points.clear();
        this->pointColours.clear();
    }
    // opacity and scale (about a point) are of this drawing alone, the shapes stay as they are
    void draw(f32 opacity = 1.f, f32 scale = 1.f, vec2 about = {}) {
        // the renderer splits what doesn't fit into its buffer without regard to where a triangle ends
        constexpr size_t MOST = 5000 * 3;
        for(size_t from = 0; from < this->points.size(); from += MOST) {
            auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
            for(size_t i = from; i < std::min(from + MOST, this->points.size()); ++i) {
                vao->addVertex(about + (this->points[i] - about) * scale);
                vao->addColor(opacity < 1.f ? faded(this->pointColours[i], opacity) : this->pointColours[i]);
            }
            g->drawVAO(vao.get());
        }
    }

   private:
    std::vector<vec2> points;
    std::vector<Color> pointColours;
};

struct Fill {
    Color top;
    Color bottom;
    bool gradient{false};
    Fill(Color color) : top(color), bottom(color) {}
    Fill(Color from, Color to) : top(from), bottom(to), gradient(true) {}
};

inline const Fill TEXT_GRADIENT{rgb(0xffffff), rgb(0xb2e5fe)};
enum class Align : u8 { LEFT, CENTER, RIGHT };

// draws in units, from an origin
struct Painter {
    f32 unit;
    vec2 origin{0.f};
    f32 alpha{1.f};

    [[nodiscard]] Painter moved(f32 x, f32 y, f32 opacity = 1.f) const {
        Painter p = *this;
        p.origin += vec2{x, y} * this->unit;
        p.alpha *= opacity;
        return p;
    }

    [[nodiscard]] vec2 at(f32 x, f32 y) const { return this->origin + vec2{x, y} * this->unit; }
    [[nodiscard]] Color tone(Color color) const { return faded(color, this->alpha); }

    void box(f32 x, f32 y, f32 w, f32 h, f32 radius, Color color, f32 shear = 0.f, const Image *image = nullptr) const {
        if(radius == 0.f && shear == 0.f && image == nullptr) {
            // thin lines stay sharp
            const vec2 from = this->at(x, y), to = this->at(x + w, y + h);
            const vec2 pos{std::round(from.x), std::round(from.y)};
            g->setColor(this->tone(color));
            g->fillRectf(pos.x, pos.y, std::round(to.x) - pos.x, std::max(1.f, std::round((to.y - from.y))));
            return;
        }
        // (it takes the position of the bottom)
        const vec2 pos = this->at(x + shear * h, y);
        Lazer::SongSelectStyle::drawRoundedSheared(pos.x, pos.y, w * this->unit, h * this->unit,
                                                   std::min(radius, std::min(w, h) * .5f) * this->unit, -shear,
                                                   this->tone(color), 0.f, Colors::BLACK, 0.f, 0.f, image);
    }

    // transparent at the start (or the end) of an axis, and the colour at the other
    void fade(f32 x, f32 y, f32 w, f32 h, f32 radius, Color color, f32 shear, bool horizontal, bool toEnd = true) const {
        const vec2 pos = this->at(x + shear * h, y);
        const f32 opacity = this->tone(color).Af();
        if(opacity <= .004f) return;
        if(!horizontal) toEnd = !toEnd;  // the shader's starts at the bottom
        Lazer::SongSelectStyle::drawRoundedSheared(pos.x, pos.y, w * this->unit, h * this->unit, radius * this->unit,
                                                   -shear, toEnd ? color.setA((u8)1) : this->tone(color), 0.f,
                                                   Colors::BLACK, 0.f, horizontal ? 1.f : 0.f, nullptr,
                                                   toEnd ? opacity * 255.f : 0.f);
    }

    void shadow(f32 x, f32 y, f32 w, f32 h, f32 radius, f32 shear = 0.f) const {
        this->box(x - 2.5f, y - 2.5f, w + 5.f, h + 5.f, radius + 2.5f, rgba(0x000000, .05f), shear);
        this->box(x - 1.f, y - 1.f, w + 2.f, h + 2.f, radius + 1.f, rgba(0x000000, .10f), shear);
    }

    void bordered(f32 x, f32 y, f32 w, f32 h, f32 radius, Color fill, Color border, f32 thickness, f32 shear) const {
        this->box(x, y, w, h, radius, border, shear);
        this->box(x + thickness * (1.02f + shear), y + thickness, w - thickness * 2.04f, h - thickness * 2.f,
                  std::max(1.f, radius - thickness), fill, shear);
    }

    [[nodiscard]] f32 textWidth(McFont *font, std::string_view text, f32 size) const {
        return font->getStringWidth(text) * fontScale(font, size) * fontSqueeze(font);
    }

    // returns the width
    f32 text(McFont *font, std::string_view value, f32 x, f32 baseline, f32 size, const Fill &fill,
             Align align = Align::LEFT, f32 maxWidth = 0.f, bool shadowed = true) const {
        if(value.empty() || !font->isReady()) return 0.f;
        const f32 squeeze = fontSqueeze(font), scale = fontScale(font, size) * squeeze;
        std::string shortened;
        f32 width = font->getStringWidth(value) * scale;
        if(maxWidth > 0.f && width > maxWidth) {
            shortened = font->ellipsize(std::string(value), maxWidth / scale);
            value = shortened;
            width = font->getStringWidth(value) * scale;
        }
        if(align != Align::LEFT) x -= align == Align::RIGHT ? width : width * .5f;

        const vec2 pos = this->at(x, baseline);
        const f32 pixels = scale * this->unit;
        const auto drawAt = [&](f32 offset, Color color) {
            g->setColor(this->tone(color));
            pushPlaced(pixels, pixels / squeeze, vec2{pos.x, std::round(pos.y) + offset});
            g->drawString(font, value);
            g->popTransform();
        };
        if(shadowed) drawAt(size * .06f * this->unit, rgba(0x000000, .2f));
        if(!fill.gradient) {
            drawAt(0.f, fill.top);
            return width;
        }

        // a font draws in one colour, so a gradient is made of strips over the line
        const f32 lineTop = pos.y - size * .84f * this->unit, line = size * this->unit;
        const f32 capitalTop = pos.y - size * .56f * this->unit;
        const int strips = std::clamp((int)(size * this->unit * .56f / 5.f), 3, 16);
        const f32 left = pos.x - size * this->unit, right = pos.x + (width + size) * this->unit;
        f32 y = lineTop - line * .2f;
        for(int i = 0; i < strips; ++i) {
            const f32 inner = std::round(capitalTop + (pos.y - capitalTop) * (f32)(i + 1) / strips);
            const f32 end = i + 1 == strips ? lineTop + line * 1.3f : inner;
            const f32 middle = capitalTop + (pos.y - capitalTop) * ((f32)i + .5f) / strips;
            g->pushClipRect(McRect{left, std::round(y), right - left, std::round(end) - std::round(y)});
            drawAt(0.f, mix(fill.top, fill.bottom, std::clamp((middle - lineTop) / line, 0.f, 1.f)));
            g->popClipRect();
            y = end;
        }
        return width;
    }

    // centred and as large as fits
    void image(const Image *image, f32 cx, f32 cy, f32 w, f32 h, Color color) const {
        if(image == nullptr || !image->isReady() || image->getWidth() <= 0 || image->getHeight() <= 0) return;
        const f32 scale = std::min(w / (f32)image->getWidth(), h / (f32)image->getHeight()) * this->unit;
        const vec2 pos = this->at(cx, cy);
        g->setColor(this->tone(color));
        pushPlaced(scale, scale, pos);
        g->drawImage(image);
        g->popTransform();
    }

    // colours: top left, top right, bottom left, bottom right
    void badge(const Image *image, f32 cx, f32 cy, f32 size, const std::array<Color, 4> &corners) const {
        if(image == nullptr || !image->isReady()) return;
        const f32 half = size * .5f * this->unit;
        g->pushTransform();
        const vec2 pos = this->at(cx, cy);
        g->translate(pos.x, pos.y);
        auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLE_STRIP);
        for(size_t i = 0; i < corners.size(); ++i) {
            const f32 u = i % 2 == 0 ? 0.f : 1.f, v = i < 2 ? 0.f : 1.f;
            vao->addVertex(vec2{(u * 2.f - 1.f) * half, (v * 2.f - 1.f) * half});
            vao->addTexcoord(vec2{u, v});
            vao->addColor(this->tone(corners[i]));
        }
        g->setColor(Colors::WHITE);
        image->bind();
        g->drawVAO(vao.get());
        image->unbind();
        g->popTransform();
    }

    // the hexagon is `size` wide
    void mod(std::string_view name, f32 cx, f32 cy, f32 size) const {
        const ModLook *look = modLook(name);
        const Color colour = look ? look->colour : RED1;
        const Color dark = mix(Colors::BLACK, colour, .1f);
        this->image(icon("mod-icon"), cx, cy, size * 135.f / 131.f, size, colour);
        if(look) {
            this->image(icon(look->icon), cx, cy, size, size, dark);
        } else {
            this->text(osu->getLazerFontBold(), name, cx, cy + size * .11f, size * .40f, dark, Align::CENTER,
                       size * .8f, false);
        }
    }
};

}  // namespace Lazer::Draw
