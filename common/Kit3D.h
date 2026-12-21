#pragma once
// A small software 3D renderer for the drum kit model (PercForge/model/drumkit.obj + .mtl, built into the plugin).
// Plain C++, no JUCE and no OpenGL: the kit is rendered into a pixel buffer that the editor caches, and mouse
// clicks are resolved by casting a ray into the same triangles, so what you see is exactly what you hit.
//   Mesh::load    parses the OBJ (objects, materials, polygons) and MTL (Kd, Ks, Ns per material).
//   Camera        orbits a target point: yaw 0 = behind the drummer looking at the kit (+z), pitch = looking down.
//   render()      z-buffered, per-pixel shaded, supersampled; transparent where there is no kit.
//   Mesh::pick()  nearest triangle along the ray through a screen point.
// The model is Y-up (Blender's OBJ default). The drummer sits at -z facing +z, so the hi-hat (+x) is on the left
// of the screen.

#include <algorithm>
#include <array>
#include <atomic>
#include <thread>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace perc3d
{
struct V3
{
    float x = 0, y = 0, z = 0;
    V3 operator+ (V3 o) const { return { x + o.x, y + o.y, z + o.z }; }
    V3 operator- (V3 o) const { return { x - o.x, y - o.y, z - o.z }; }
    V3 operator* (float k) const { return { x * k, y * k, z * k }; }
    V3 operator* (V3 o) const { return { x * o.x, y * o.y, z * o.z }; }
};
inline float dot (V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross (V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
inline float len (V3 a) { return std::sqrt (dot (a, a)); }
inline V3 norm (V3 a) { const float l = len (a); return l > 1e-12f ? a * (1.0f / l) : V3 { 0, 1, 0 }; }

struct Material
{
    std::string name;
    V3 kd { 0.6f, 0.6f, 0.6f }, ks { 0.5f, 0.5f, 0.5f };
    float ns = 100.0f;
    enum Look { Painted, Gold, Chrome, Hardware, Head } look = Painted;
};

// A flat round face of a piece (a drum head, the top of a cymbal): where the "middle" and the "rim" are.
struct Disk { V3 centre, normal; float radius = 0; };

struct Object
{
    std::string name;
    V3 lo { 1e9f, 1e9f, 1e9f }, hi { -1e9f, -1e9f, -1e9f };
    std::vector<Disk> disks;    // every polygon with 12+ corners (heads, cymbal tops)

    // the head you play: the highest one (toms, snare, cymbals), or the one nearest the drummer (bass drum)
    Disk playDisk (bool front) const
    {
        Disk best;
        float score = -1e9f;
        for (const auto& d : disks)
        {
            const float s = front ? -d.centre.z : d.centre.y;
            if (s > score) { score = s; best = d; }
        }
        if (disks.empty())
        {
            best.centre = (lo + hi) * 0.5f;
            best.normal = { 0, 1, 0 };
            best.radius = 0.5f * std::max (hi.x - lo.x, hi.z - lo.z);
        }
        return best;
    }
};

struct Tri { int v[3], n[3]; int mat, obj; };

struct Hit { int obj = -1; V3 point; float t = 0; };

struct Mesh
{
    std::vector<V3> pos, nrm;
    std::vector<Tri> tris;
    std::vector<Material> mats;
    std::vector<Object> objs;
    V3 lo { 1e9f, 1e9f, 1e9f }, hi { -1e9f, -1e9f, -1e9f };

    bool empty() const { return tris.empty(); }

    int findObject (std::string_view name) const
    {
        for (size_t i = 0; i < objs.size(); ++i)
            if (objs[i].name == name) return (int) i;
        return -1;
    }

    void load (std::string_view obj, std::string_view mtl)
    {
        *this = {};
        parseMtl (mtl);
        int curMat = materialIndex ("default"), curObj = -1;
        std::vector<int> fv, fn;
        forEachLine (obj, [&] (std::string_view line)
        {
            auto w = word (line);
            if (w == "v")       { pos.push_back (readV3 (line)); }
            else if (w == "vn") { nrm.push_back (norm (readV3 (line))); }
            else if (w == "o" || w == "g")
            {
                objs.push_back ({});
                objs.back().name = std::string (trim (line));
                curObj = (int) objs.size() - 1;
                curMat = materialIndex (isCymbalName (objs.back().name) ? "cymbal (by name)" : "default");
            }
            else if (w == "usemtl")
            {
                // a cymbal stays bronze whatever paint the model gives it (Blender exports often reuse the shell's)
                if (curObj < 0 || ! isCymbalName (objs[(size_t) curObj].name)) curMat = materialIndex (trim (line));
            }
            else if (w == "f")
            {
                if (curObj < 0) { objs.push_back ({}); objs.back().name = "kit"; curObj = 0; }
                fv.clear(); fn.clear();
                for (auto c = word (line); ! c.empty(); c = word (line))
                {
                    // v, v/vt, v//vn, v/vt/vn; negative = counted from the end
                    const int vi = std::atoi (std::string (c).c_str());
                    int ni = 0;
                    if (auto s1 = c.find ('/'); s1 != std::string_view::npos)
                        if (auto s2 = c.find ('/', s1 + 1); s2 != std::string_view::npos)
                            ni = std::atoi (std::string (c.substr (s2 + 1)).c_str());
                    fv.push_back (vi < 0 ? (int) pos.size() + vi : vi - 1);
                    fn.push_back (ni == 0 ? -1 : ni < 0 ? (int) nrm.size() + ni : ni - 1);
                }
                addFace (fv, fn, curMat, curObj);
            }
        });
        // drop faces that point outside the arrays (a broken file must not crash the plugin)
        tris.erase (std::remove_if (tris.begin(), tris.end(), [this] (const Tri& t)
        {
            for (int k = 0; k < 3; ++k)
                if (t.v[k] < 0 || t.v[k] >= (int) pos.size() || t.n[k] >= (int) nrm.size()) return true;
            return false;
        }), tris.end());
        for (const auto& t : tris)
            for (int k = 0; k < 3; ++k)
            {
                const V3 p = pos[(size_t) t.v[k]];
                auto& o = objs[(size_t) t.obj];
                o.lo = { std::min (o.lo.x, p.x), std::min (o.lo.y, p.y), std::min (o.lo.z, p.z) };
                o.hi = { std::max (o.hi.x, p.x), std::max (o.hi.y, p.y), std::max (o.hi.z, p.z) };
                lo = { std::min (lo.x, p.x), std::min (lo.y, p.y), std::min (lo.z, p.z) };
                hi = { std::max (hi.x, p.x), std::max (hi.y, p.y), std::max (hi.z, p.z) };
            }
    }

    // moves the vertices of one object through f (and the centres of its round faces); call updateBounds() after
    template <typename F> void transformObject (int obj, F&& f)
    {
        std::vector<bool> seen (pos.size(), false);
        for (const auto& t : tris)
            if (t.obj == obj)
                for (int k = 0; k < 3; ++k)
                    if (! seen[(size_t) t.v[k]]) { seen[(size_t) t.v[k]] = true; pos[(size_t) t.v[k]] = f (pos[(size_t) t.v[k]]); }
        for (auto& d : objs[(size_t) obj].disks) d.centre = f (d.centre);
    }
    void updateBounds()
    {
        lo = { 1e9f, 1e9f, 1e9f }; hi = { -1e9f, -1e9f, -1e9f };
        for (auto& o : objs) { o.lo = lo; o.hi = hi; }
        for (const auto& t : tris)
            for (int k = 0; k < 3; ++k)
            {
                const V3 p = pos[(size_t) t.v[k]];
                auto& o = objs[(size_t) t.obj];
                o.lo = { std::min (o.lo.x, p.x), std::min (o.lo.y, p.y), std::min (o.lo.z, p.z) };
                o.hi = { std::max (o.hi.x, p.x), std::max (o.hi.y, p.y), std::max (o.hi.z, p.z) };
                lo = { std::min (lo.x, p.x), std::min (lo.y, p.y), std::min (lo.z, p.z) };
                hi = { std::max (hi.x, p.x), std::max (hi.y, p.y), std::max (hi.z, p.z) };
            }
    }

    // nearest triangle along the ray (both sides count); playable[obj] = false: clicks pass through (stands)
    Hit pick (V3 o, V3 d, const std::vector<bool>* playable = nullptr) const
    {
        Hit best;
        best.t = 1e30f;
        for (const auto& t : tris)
        {
            if (playable != nullptr && ! (*playable)[(size_t) t.obj]) continue;
            const V3 a = pos[(size_t) t.v[0]], e1 = pos[(size_t) t.v[1]] - a, e2 = pos[(size_t) t.v[2]] - a;
            const V3 p = cross (d, e2);
            const float det = dot (e1, p);
            if (std::abs (det) < 1e-12f) continue;
            const float inv = 1.0f / det;
            const V3 s = o - a;
            const float u = dot (s, p) * inv;
            if (u < 0.0f || u > 1.0f) continue;
            const V3 q = cross (s, e1);
            const float v = dot (d, q) * inv;
            if (v < 0.0f || u + v > 1.0f) continue;
            const float tt = dot (e2, q) * inv;
            if (tt > 1e-4f && tt < best.t) { best.t = tt; best.obj = t.obj; }
        }
        if (best.obj >= 0) best.point = o + d * best.t;
        return best;
    }

private:
    template <typename F> static void forEachLine (std::string_view s, F&& f)
    {
        size_t i = 0;
        while (i < s.size())
        {
            size_t e = s.find ('\n', i);
            if (e == std::string_view::npos) e = s.size();
            auto line = s.substr (i, e - i);
            if (! line.empty() && line.back() == '\r') line.remove_suffix (1);
            f (line);
            i = e + 1;
        }
    }
    static std::string_view trim (std::string_view s)
    {
        while (! s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix (1);
        while (! s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix (1);
        return s;
    }
    // takes the next word off the front of s
    static std::string_view word (std::string_view& s)
    {
        s = trim (s);
        size_t e = 0;
        while (e < s.size() && s[e] != ' ' && s[e] != '\t') ++e;
        auto w = s.substr (0, e);
        s.remove_prefix (e);
        return w;
    }
    static V3 readV3 (std::string_view s)
    {
        V3 r;
        float* c[] { &r.x, &r.y, &r.z };
        for (auto* p : c)
            *p = (float) std::atof (std::string (word (s)).c_str());
        return r;
    }

    static bool isCymbalName (const std::string& name)
    {
        std::string n;
        for (char c : name) n += (char) std::tolower ((unsigned char) c);
        if (n.find ("stand") != std::string::npos) return false;
        for (const char* k : { "crash", "ride", "hihat", "hi-hat", "hat", "splash", "china", "cymbal", "stack" })
            if (n.find (k) != std::string::npos) return true;
        return false;
    }

    int materialIndex (std::string_view name)
    {
        for (size_t i = 0; i < mats.size(); ++i)
            if (mats[i].name == name) return (int) i;
        mats.push_back ({});
        mats.back().name = std::string (name);
        classify (mats.back());
        return (int) mats.size() - 1;
    }

    // how each material looks: chosen from its name and colour (Blender's MTL can't describe metal)
    static void classify (Material& m)
    {
        std::string n;
        for (char c : m.name) n += (char) std::tolower ((unsigned char) c);
        auto has = [&] (const char* s) { return n.find (s) != std::string::npos; };
        const float sat = std::max ({ m.kd.x, m.kd.y, m.kd.z }) - std::min ({ m.kd.x, m.kd.y, m.kd.z });
        if (has ("cymbal") || has ("bronze") || has ("brass") || has ("gold"))
        {
            m.look = Material::Gold;
            if (n == "cymbal (by name)") m.kd = { 0.80f, 0.50f, 0.17f };
        }
        else if (has ("skin") || has ("head")) m.look = Material::Head;
        else if (n == "default" || has ("chrome") || has ("metal") || has ("steel")) m.look = Material::Chrome;
        else if (sat < 0.05f) m.look = Material::Hardware;   // grey parts: satin metal (hoops, the bass drum's back)
        else m.look = Material::Painted;
    }

    void parseMtl (std::string_view mtl)
    {
        Material* cur = nullptr;
        forEachLine (mtl, [&] (std::string_view line)
        {
            auto w = word (line);
            if (w == "newmtl") { cur = &mats[(size_t) materialIndex (trim (line))]; }
            else if (cur == nullptr) return;
            else if (w == "Kd") cur->kd = readV3 (line);
            else if (w == "Ks") cur->ks = readV3 (line);
            else if (w == "Ns") cur->ns = (float) std::atof (std::string (trim (line)).c_str());
            else return;
            classify (*cur);
        });
    }

    void addFace (const std::vector<int>& fv, const std::vector<int>& fn, int mat, int obj)
    {
        const size_t n = fv.size();
        if (n < 3) return;
        for (size_t i = 1; i + 1 < n; ++i)   // fan: the model's polygons are convex
            tris.push_back ({ { fv[0], fv[i], fv[i + 1] }, { fn[0], fn[i], fn[i + 1] }, mat, obj });
        if (n < 12) return;
        Disk d;
        V3 nn;
        for (size_t i = 0; i < n; ++i)
        {
            if (fv[i] < 0 || fv[i] >= (int) pos.size()) return;
            const V3 a = pos[(size_t) fv[i]], b = pos[(size_t) fv[(i + 1) % n]];
            d.centre = d.centre + a;
            nn = nn + V3 { (a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y) };   // Newell
        }
        d.centre = d.centre * (1.0f / (float) n);
        d.normal = norm (nn);
        if (d.normal.y < -0.3f || (std::abs (d.normal.y) <= 0.3f && d.normal.z > 0.0f)) d.normal = d.normal * -1.0f;   // up, or toward the drummer
        for (size_t i = 0; i < n; ++i) d.radius += len (pos[(size_t) fv[i]] - d.centre);
        d.radius /= (float) n;
        objs[(size_t) obj].disks.push_back (d);
    }
};

// ====================================================================== camera
// frames per second of a view that draws when it moves: tick() once per frame drawn (now in seconds); fps() is
// averaged over half a second, 0 once nothing was drawn for a second (the view is still, nothing to measure)
struct FpsMeter
{
    bool tick (double now)   // true when the number changed
    {
        ++frames;
        last = now;
        if (start < 0.0) { start = now; frames = 0; return false; }
        if (now - start < 0.5) return false;
        const float f = (float) frames / (float) (now - start);
        start = now;
        frames = 0;
        const bool changed = std::lround (f) != std::lround (value);
        value = f;
        return changed;
    }
    float fps (double now) const { return now - last > 1.0 ? 0.0f : value; }
    double start = -1.0, last = -100.0;
    int frames = 0;
    float value = 0.0f;
};

struct Camera
{
    V3 target { 0, 0.4f, -0.4f };
    float yaw = 0.0f, pitch = 0.62f, dist = 5.0f, fovY = 0.62f;   // radians; yaw 0 = behind the drummer
    // screen mapping (pixels): sx = cx + f * x / z, sy = cy - f * y / z in camera space
    float f = 500.0f, cx = 0, cy = 0;
    V3 eye, fwd, right, up;

    void update()
    {
        const float cp = std::cos (pitch);
        eye = target + V3 { std::sin (yaw) * cp * dist, std::sin (pitch) * dist, -std::cos (yaw) * cp * dist };
        fwd = norm (target - eye);
        right = norm (cross (fwd, { 0, 1, 0 }));
        up = cross (right, fwd);
    }
    V3 toCam (V3 p) const { const V3 d = p - eye; return { dot (d, right), dot (d, up), dot (d, fwd) }; }
    bool project (V3 p, float& sx, float& sy) const
    {
        const V3 c = toCam (p);
        if (c.z < 0.05f) return false;
        sx = cx + f * c.x / c.z;
        sy = cy - f * c.y / c.z;
        return true;
    }
    void ray (float sx, float sy, V3& o, V3& d) const
    {
        o = eye;
        d = norm (fwd + right * ((sx - cx) / f) + up * ((cy - sy) / f));
    }

    // centre and scale the model's current outline in a w x h box (keeps a margin)
    void fit (const Mesh& m, float w, float h, float margin = 0.04f)
    {
        update();
        f = 1.0f; cx = 0; cy = 0;
        float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
        for (const auto& p : m.pos)
        {
            float sx, sy;
            if (! project (p, sx, sy)) continue;
            x0 = std::min (x0, sx); x1 = std::max (x1, sx); y0 = std::min (y0, sy); y1 = std::max (y1, sy);
        }
        if (x1 <= x0 || y1 <= y0) { f = h; cx = w * 0.5f; cy = h * 0.5f; return; }
        f = std::min (w * (1.0f - 2 * margin) / (x1 - x0), h * (1.0f - 2 * margin) / (y1 - y0));
        cx = w * 0.5f - f * (x0 + x1) * 0.5f;
        cy = h * 0.5f - f * (y0 + y1) * 0.5f;
    }
};

// ====================================================================== shading
namespace detail
{
    inline float clamp01 (float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
    inline float smooth (float a, float b, float v) { const float t = clamp01 ((v - a) / (b - a)); return t * t * (3 - 2 * t); }

    // a studio around the kit: dark floor, soft overhead boxes, a warm window on the left (seen in metal)
    inline V3 environment (V3 r)
    {
        const float sky = smooth (-0.15f, 0.9f, r.y);
        V3 c = V3 { 0.04f, 0.035f, 0.04f } * (1 - sky) + V3 { 0.38f, 0.40f, 0.46f } * sky;
        c = c + V3 { 1.8f, 1.8f, 1.9f } * smooth (0.85f, 0.96f, r.y);
        c = c + V3 { 1.2f, 0.85f, 0.55f } * smooth (0.8f, 0.96f, dot (r, V3 { 0.86f, 0.38f, -0.34f }));
        c = c + V3 { 0.6f, 0.7f, 0.9f } * smooth (0.85f, 0.97f, dot (r, V3 { -0.8f, 0.3f, 0.52f }));
        const float horizon = std::exp (-r.y * r.y * 40.0f) * 0.3f;
        return c + V3 { horizon, horizon, horizon * 1.1f };
    }

    inline float powi (float x, int n) { float r = 1; while (n--) r *= x; return r; }
    // x^p for the highlights, cheap (Schlick's approximation)
    inline float specPow (float x, float p) { return x <= 0 ? 0 : x / (p - x * p + x); }

    inline V3 shade (const Material& m, V3 n, V3 v)
    {
        static const V3 key = norm ({ 0.45f, 1.0f, -0.55f }), fill = norm ({ -0.7f, 0.45f, 0.35f }), back = norm ({ 0.0f, 0.6f, 1.0f });
        const float nv = std::max (0.0f, dot (n, v));
        const V3 r = n * (2 * dot (n, v)) - v;
        auto spec = [&] (V3 l, float power) { return specPow (std::max (0.0f, dot (n, norm (l + v))), power); };
        const float amb = 0.05f + 0.08f * (0.5f + 0.5f * n.y);
        const float dif = 0.9f * std::max (0.0f, dot (n, key)) + 0.28f * std::max (0.0f, dot (n, fill)) + 0.2f * std::max (0.0f, dot (n, back));
        const float fres = 0.04f + 0.96f * powi (1 - nv, 5);
        switch (m.look)
        {
            case Material::Gold:
            {
                const V3 tint = m.kd;
                const V3 env = environment (r);
                const V3 soft { env.x / (1 + env.x * 0.8f), env.y / (1 + env.y * 0.8f), env.z / (1 + env.z * 0.8f) };   // bronze is not a mirror
                return tint * soft * 0.75f + tint * (dif * 0.45f + amb) + V3 { 1, 0.85f, 0.6f } * (spec (key, 90.0f) * 0.8f);
            }
            case Material::Chrome:
                return environment (r) * 0.7f + V3 { 0.02f, 0.02f, 0.02f } + V3 { 1, 1, 1 } * (spec (key, 250.0f) * 1.8f);
            case Material::Hardware:
                return m.kd * (amb + dif) * 0.8f + environment (r) * (0.25f + 0.3f * fres) + V3 { 1, 1, 1 } * (spec (key, 60.0f) * 0.4f);
            case Material::Head:
                return m.kd * (amb + dif) + V3 { 1, 1, 1 } * (spec (key, 12.0f) * 0.05f + fres * 0.05f);
            case Material::Painted:
            default:
                // lacquered shell: the colour, a clear coat reflecting the room, a sharp highlight
                return m.kd * (amb + dif) + environment (r) * (fres * 0.5f + 0.03f) + V3 { 1, 1, 1 } * (spec (key, 120.0f) * 0.7f * m.ks.x);
        }
    }

    // linear light -> soft shoulder -> sRGB byte, as a table
    inline std::uint8_t toByte (float linear)
    {
        static const auto table = []
        {
            std::array<std::uint8_t, 4097> t {};
            for (size_t i = 0; i < t.size(); ++i)
            {
                const float x = (float) i / 1024.0f;
                const float y = 1.0f - std::exp (-x * 1.25f);
                t[i] = (std::uint8_t) std::lround (255.0f * std::pow (clamp01 (y), 1.0f / 2.2f));
            }
            return t;
        }();
        const float x = linear * 1024.0f;
        return table[x <= 0 ? 0 : x >= 4096.0f ? 4096 : (size_t) x];
    }
}

// Depth of an image rendered earlier with the same camera (1 / distance per output pixel, 0 = nothing there), so a
// second mesh (the drummer) can be drawn into it: an output pixel (x, y) of the second render is pixel (x + ox, y + oy)
// of this map, and a sample is hidden where the earlier image is nearer.
struct DepthMap
{
    const float* z = nullptr;
    int w = 0, h = 0, ox = 0, oy = 0;
    float at (int x, int y) const
    {
        x += ox; y += oy;
        return (x < 0 || y < 0 || x >= w || y >= h) ? 0.0f : z[(size_t) y * (size_t) w + (size_t) x];
    }
};

// Renders the mesh into w x h premultiplied ARGB pixels (0 = nothing there), ss x ss samples per pixel.
// The camera's f, cx, cy are in output pixels. Horizontal bands are rendered on several threads; within a band
// the nearest triangle per sample is found first and only that one is shaded.
// depthOut (optional) receives the depth of each output pixel (its nearest sample); behind (optional) hides what is
// behind an earlier render. unlit: every material is drawn in its own flat colour, no light (and cheaper).
inline void render (const Mesh& m, const Camera& cam, int w, int h, int ss, std::vector<std::uint32_t>& out,
                    std::vector<float>* depthOut = nullptr, const DepthMap* behind = nullptr, bool unlit = false)
{
    out.assign ((size_t) w * (size_t) h, 0u);
    if (depthOut != nullptr) depthOut->assign ((size_t) std::max (0, w) * (size_t) std::max (0, h), 0.0f);
    if (m.empty() || w <= 0 || h <= 0) return;
    ss = std::max (1, ss);
    const int W = w * ss;
    const float k = (float) ss;

    struct PV { float sx, sy, iz; bool ok; };
    std::vector<PV> pv (m.pos.size());
    for (size_t i = 0; i < m.pos.size(); ++i)
    {
        const V3 c = cam.toCam (m.pos[i]);
        pv[i].ok = c.z > 0.05f;
        if (pv[i].ok)
        {
            pv[i].iz = 1.0f / c.z;
            pv[i].sx = (cam.cx + cam.f * c.x * pv[i].iz) * k;
            pv[i].sy = (cam.cy - cam.f * c.y * pv[i].iz) * k;
        }
    }
    struct ST { int tri, x0, x1, y0, y1; float inv; };
    std::vector<ST> st;
    st.reserve (m.tris.size());
    for (size_t ti = 0; ti < m.tris.size(); ++ti)
    {
        const auto& t = m.tris[ti];
        const PV& a = pv[(size_t) t.v[0]]; const PV& b = pv[(size_t) t.v[1]]; const PV& c = pv[(size_t) t.v[2]];
        if (! (a.ok && b.ok && c.ok)) continue;
        const float area = (b.sx - a.sx) * (c.sy - a.sy) - (b.sy - a.sy) * (c.sx - a.sx);
        if (std::abs (area) < 1e-9f) continue;
        const int x0 = std::max (0, (int) std::floor (std::min ({ a.sx, b.sx, c.sx })));
        const int x1 = std::min (W - 1, (int) std::ceil (std::max ({ a.sx, b.sx, c.sx })));
        const int y0 = std::max (0, (int) std::floor (std::min ({ a.sy, b.sy, c.sy })));
        const int y1 = std::min (h * ss - 1, (int) std::ceil (std::max ({ a.sy, b.sy, c.sy })));
        if (x0 > x1 || y0 > y1) continue;
        st.push_back ({ (int) ti, x0, x1, y0, y1, 1.0f / area });
    }

    // unlit: each material's colour as it is (its diffuse colour, linear -> sRGB)
    std::vector<std::uint32_t> flatColour (m.mats.size());
    for (size_t i = 0; i < m.mats.size(); ++i)
    {
        auto byte = [] (float c) { return (std::uint32_t) std::lround (255.0f * std::pow (detail::clamp01 (c), 1.0f / 2.2f)); };
        const V3 kd = m.mats[i].kd;
        flatColour[i] = 0xff000000u | (byte (kd.x) << 16) | (byte (kd.y) << 8) | byte (kd.z);
    }

    constexpr int bandRows = 24;   // output rows per band
    const int bands = (h + bandRows - 1) / bandRows;
    std::atomic<int> nextBand { 0 };

    auto worker = [&]
    {
        std::vector<float> zbuf, q0b, q1b;
        std::vector<int> tid;
        std::vector<std::uint32_t> col;
        for (int band = nextBand++; band < bands; band = nextBand++)
        {
            const int oy0 = band * bandRows, oy1 = std::min (h, oy0 + bandRows);
            const int Y0 = oy0 * ss, Y1 = oy1 * ss, BH = Y1 - Y0;
            const size_t n = (size_t) W * (size_t) BH;
            zbuf.assign (n, 0.0f); tid.assign (n, -1); q0b.resize (n); q1b.resize (n); col.assign (n, 0u);

            // visibility: nearest triangle and its (perspective-correct) weights per sample
            for (const auto& s : st)
            {
                if (s.y1 < Y0 || s.y0 >= Y1) continue;
                const auto& t = m.tris[(size_t) s.tri];
                const PV& a = pv[(size_t) t.v[0]]; const PV& b = pv[(size_t) t.v[1]]; const PV& c = pv[(size_t) t.v[2]];
                const int ya = std::max (s.y0, Y0), yb = std::min (s.y1, Y1 - 1);
                // w0 = A0 x + B0 y + C0 (screen-space barycentrics), likewise w1
                const float A0 = -(c.sy - b.sy) * s.inv, B0 = (c.sx - b.sx) * s.inv;
                const float C0 = ((b.sx) * (c.sy) - (b.sy) * (c.sx)) * s.inv;
                const float A1 = -(a.sy - c.sy) * s.inv, B1 = (a.sx - c.sx) * s.inv;
                const float C1 = ((c.sx) * (a.sy) - (c.sy) * (a.sx)) * s.inv;
                for (int y = ya; y <= yb; ++y)
                {
                    const float py = (float) y + 0.5f;
                    float w0 = A0 * ((float) s.x0 + 0.5f) + B0 * py + C0;
                    float w1 = A1 * ((float) s.x0 + 0.5f) + B1 * py + C1;
                    size_t idx = (size_t) (y - Y0) * (size_t) W + (size_t) s.x0;
                    for (int x = s.x0; x <= s.x1; ++x, w0 += A0, w1 += A1, ++idx)
                    {
                        const float w2 = 1.0f - w0 - w1;
                        if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                        const float iz = w0 * a.iz + w1 * b.iz + w2 * c.iz;
                        if (iz <= zbuf[idx]) continue;
                        if (behind != nullptr && iz <= behind->at (x / ss, y / ss) * 1.0005f) continue;
                        zbuf[idx] = iz;
                        tid[idx] = s.tri;
                        q0b[idx] = w0 * a.iz / iz;
                        q1b[idx] = w1 * b.iz / iz;
                    }
                }
            }
            // shading, once per visible sample
            for (size_t idx = 0; idx < n; ++idx)
            {
                if (tid[idx] < 0) continue;
                const auto& t = m.tris[(size_t) tid[idx]];
                if (unlit) { col[idx] = flatColour[(size_t) t.mat]; continue; }
                const float q0 = q0b[idx], q1 = q1b[idx], q2 = 1.0f - q0 - q1;
                const V3 pa = m.pos[(size_t) t.v[0]], pb = m.pos[(size_t) t.v[1]], pc = m.pos[(size_t) t.v[2]];
                V3 nn;
                if (t.n[0] >= 0 && t.n[1] >= 0 && t.n[2] >= 0)
                    nn = m.nrm[(size_t) t.n[0]] * q0 + m.nrm[(size_t) t.n[1]] * q1 + m.nrm[(size_t) t.n[2]] * q2;
                else
                    nn = cross (pb - pa, pc - pa);
                V3 nrm = norm (nn);
                const V3 p = pa * q0 + pb * q1 + pc * q2;
                const V3 v = norm (cam.eye - p);
                if (dot (nrm, v) < 0) nrm = nrm * -1.0f;
                const V3 lit = detail::shade (m.mats[(size_t) t.mat], nrm, v);
                col[idx] = 0xff000000u | ((std::uint32_t) detail::toByte (lit.x) << 16)
                         | ((std::uint32_t) detail::toByte (lit.y) << 8) | (std::uint32_t) detail::toByte (lit.z);
            }
            // box filter down to the output (coverage becomes alpha, so the edges blend with the backdrop)
            const float inv = 1.0f / (float) (ss * ss);
            for (int y = oy0; y < oy1; ++y)
                for (int x = 0; x < w; ++x)
                {
                    std::uint32_t r = 0, g = 0, bl = 0, al = 0;
                    if (depthOut != nullptr)
                    {
                        float z = 0.0f;
                        for (int j = 0; j < ss; ++j)
                            for (int i = 0; i < ss; ++i)
                                z = std::max (z, zbuf[(size_t) ((y - oy0) * ss + j) * (size_t) W + (size_t) (x * ss + i)]);
                        (*depthOut)[(size_t) y * (size_t) w + (size_t) x] = z;
                    }
                    for (int j = 0; j < ss; ++j)
                    {
                        const std::uint32_t* row = col.data() + (size_t) ((y - oy0) * ss + j) * (size_t) W + (size_t) (x * ss);
                        for (int i = 0; i < ss; ++i)
                        {
                            const std::uint32_t c = row[i];
                            if (c == 0) continue;
                            al += 255; r += (c >> 16) & 255; g += (c >> 8) & 255; bl += c & 255;
                        }
                    }
                    if (al == 0) continue;
                    out[(size_t) y * (size_t) w + (size_t) x] = ((std::uint32_t) ((float) al * inv + 0.5f) << 24)
                        | ((std::uint32_t) ((float) r * inv + 0.5f) << 16) | ((std::uint32_t) ((float) g * inv + 0.5f) << 8)
                        | (std::uint32_t) ((float) bl * inv + 0.5f);
                }
        }
    };
    const int threads = std::max (1, std::min ({ (int) std::thread::hardware_concurrency(), 8, bands }));
    std::vector<std::thread> pool;
    for (int i = 1; i < threads; ++i) pool.emplace_back (worker);
    worker();
    for (auto& t : pool) t.join();
}
} // namespace perc3d
