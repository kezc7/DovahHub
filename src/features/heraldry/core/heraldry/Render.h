#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/heraldry/Arms.h"
#include "core/heraldry/Banner.h"

// The renderer (docs/DESIGN.md §5): arms to a standalone SVG document. Pure string work over the model, safe on any
// thread. Ported from the page's reference (draw.js), with each charge drawn once per document in <defs> and placed
// with <use>, so a grid of thumbnails fits DovahHub's 1 MiB reply (Phase 0, S5).
namespace dovah::heraldry
{
    // How the arms are painted (DHR-26). EnamelPaint, the default: enamel colours, warm ink, a soft light from the upper
    // left, a narrow gold rim, and on a large shield only a faint paint grain (an SVG filter, never on thumbnails).
    // Enamel: the same without the grain. Quiet: enamel colours, warm ink and a softer light, plain edge. Flat: the
    // first look, flat colours and near-black ink.
    // DHR-101: Weathered draws as Enamel; its wear (chipped rim, scratches, faded cloth) is added to the in-world
    // textures only, by the rasteriser (Raster.h's Wear). Appended: a finish is kept by its name.
    enum class Finish : std::uint8_t
    {
        EnamelPaint,
        Enamel,
        Quiet,
        Flat,
        Weathered,
        kCount
    };
    std::string_view      Name(Finish a_finish);       // "enamelPaint", "enamel", "quiet", "flat", "weathered"
    std::optional<Finish> FinishNamed(std::string_view a_name);

    enum class View : std::uint8_t { Whole, ChiefCharge, Chief, ChiefEdge, Centre, Achievement };  // the last: DHR-50

    struct RenderOptions
    {
        std::string id;          // prefix for the document's ids (letters, digits, - and _); "dh" when empty
        int         width = 0;   // pixel width (the height follows, 6:5); 0 leaves the size to the page
        Finish      finish = Finish::EnamelPaint;
        bool        large = false;  // the main view: EnamelPaint adds its grain only here
        // For an in-world texture (DHR-29): no light, rim or grain (the game lights the cloth). Arms become a banner of
        // arms: laid out as on the Imperial shape and cropped to its box (viewBox 10 10 180 220), so the field and
        // charges fill the cloth. A banner design is drawn as it is, inside a plain outline, on undyed linen. Either
        // way the document says preserveAspectRatio="none", to be drawn into a square texture.
        bool        cloth = false;
        // For a shield's face in the world (DHR-35): the arms painted on the heater and cropped to its box (viewBox
        // 10 8 180 224, preserveAspectRatio="none"), so the box maps onto the shield mesh's face. The finish's edge
        // stays (a gold rim, or an outline); no light or grain (the game lights the shield). Outside the shape, the
        // edge's colour, so nothing pale shows at the face's border. Arms only; whatever shape they are drawn on.
        bool        shield = false;
        // For the cape in the world (DHR-36): a tall cloth (viewBox 0 0 200 480, preserveAspectRatio="none") in the
        // field's first tincture, with the arms on a heater, edged in the finish and unlit, on the upper back (the box
        // 35 36 to 165 192). Arms only.
        bool        cape = false;
        // The Herald page's own view of the arms (DHR-40): each charge in a group the page can drag,
        // <g data-spot="F0" transform="translate(x y)">, F on the field and C on the chief, numbered in the
        // arrangement's order. Off, the document is exactly as before.
        bool        spots = false;
        // For a horse's barding (DHR-42): two flanks side by side (viewBox 0 0 680 200, preserveAspectRatio="none"), the
        // left flank in the left half with the horse's front at its left edge, the right flank in the right half, a
        // mirror of the left so the arms face forward on both sides. Each is the field's first tincture with a hem band
        // (Or, or gules on a metal) and the arms as an unlit shield, edged in the finish, low on the flank where the
        // saddle doesn't cover it, drawn a little wide to suit the flank's shape (the 1.165 the mesh's UVs squeeze).
        bool        barding = false;
        // For the tabard (DHR-23): a square texture holding two panels side by side, the front in the left half and the
        // back in the right (viewBox 0 0 200 200, preserveAspectRatio="none"; tools/blender/tabard_model.py maps it).
        // Each is the field's first tincture with the arms as a banner of arms (as on cloth) the panel's width, at
        // their own proportions on the body, from just under the neckline; below them the field, which the tabard's
        // inside shows too (its UVs are all one spot there, at 50 180). Trimmed round the sides, the hem and the neck
        // opening in the arms' metal (the first metal they bear, field first, as the mantling's lining), with an ink
        // line at the trim's inner edge. Arms only.
        bool        tabard = false;
        // For the Herald page's pickers whose choice is small on the shield (DHR-43): a close-up of where it is, so it
        // fills a thumbnail. Whole: the shield. ChiefCharge: the chief's middle charge (the middle two fifths of the
        // width, the chief and a little of the field below). Chief: the whole chief, edge to edge, and a little below.
        // ChiefEdge: the middle of the chief's lower edge, where its line shows.
        // Centre: a square round the field's centre, where the main ordinary's edges and the lines of partition run.
        // The chief views need a chief; without one, the whole shield as usual.
        View        view = View::Whole;
        // DHR-102: only the arms' canton (a Thane's, or of honour) and mark of cadency, with no field under them: what
        // the bearer wears over quartered arms, drawn over the quarters
        bool        marksOnly = false;
        // DHR-103: the mark of cadency in this tincture rather than the one chosen against these arms (over quartered
        // arms, chosen against both quarters it lies across)
        std::optional<Tincture> markTincture;
    };

    // viewBox 0 0 200 240; no text, scripts, images or outside references; <use> only points inside the document
    std::string RenderSvg(const Arms& a_arms, const RenderOptions& a_options = {});
    // DHR-21: a married couple's arms impaled: a_dexter's on the left as the shield is seen, a_sinister's on the right,
    // each narrowed into its half (its charges kept in proportion), on a_dexter's shape. The whole shield only: no
    // close-ups, spots or in-world forms.
    // DHR-50: the full achievement: the shield with its helm, mantling, torse and crest above, supporters either side
    // on a compartment, and a scroll under it when there is a motto (its words are the page's: no text in the drawing;
    // the scroll's band says where, data-motto="x y" in its 600 x 560 frame)
    std::string RenderAchievement(const Arms& a_arms, const RenderOptions& a_options = {});
    // DHR-101: the shield's face as a mask, in the face texture's frame (as RenderOptions::shield draws it): white where
    // the heater is, nothing outside, for the rasteriser to find the rim by
    std::string ShieldFaceMask();
    std::string RenderImpaled(const Arms& a_dexter, const Arms& a_sinister, const RenderOptions& a_options = {});
    // DHR-99: two coats quarterly: a_first's in the first and fourth quarters, a_second's in the second and third, each
    // in proportion in its quarter. The whole shield and the in-world forms (shield, cape, tabard, barding, cloth); no
    // close-ups or spots. Neither coat's Thane's canton, augmentation or mark of cadency is drawn in its quarter; the
    // first's (the bearer's) are drawn over the whole shield (DHR-102).
    std::string RenderQuartered(const Arms& a_first, const Arms& a_second, const RenderOptions& a_options = {});

    // A thumbnail batch for one reply: renders from a_first on until the next would take the JSON-escaped total past
    // a_budget (always at least one). more is true when it stopped early; next is where to ask again. Thumbnails are
    // never large, so they carry no grain.
    struct Batch
    {
        std::vector<std::string> svgs;
        std::size_t              escapedBytes = 0;
        std::size_t              next = 0;
        bool                     more = false;
    };
    inline constexpr std::size_t kReplyBudget = 900 * 1024;
    Batch RenderBatch(std::span<const Arms> a_list, std::size_t a_first, std::string_view a_idPrefix, Finish a_finish = Finish::EnamelPaint,
                      std::size_t a_budget = kReplyBudget, View a_view = View::Whole);

    // ---- banners (DHR-27) --------------------------------------------------------------------------------------------------
    // The same document as the arms (viewBox 0 0 200 240, finish and edge alike). Layer i is a group with the id
    // "<id>l<i>" and a transform of translate (and rotate), so the page can move one live while it is dragged.
    std::string RenderBanner(const Banner& a_banner, const RenderOptions& a_options = {});
    Batch       RenderBannerBatch(std::span<const Banner> a_list, std::size_t a_first, std::string_view a_idPrefix, Finish a_finish = Finish::EnamelPaint,
                      std::size_t a_budget = kReplyBudget);
    std::string_view BannerShapePath(BannerShape a_shape);

    // ---- geometry, for the tests and the page's layout ------------------------------------------------------------------
    struct Spot
    {
        double x = 0, y = 0, size = 0;
    };
    bool              InsideShield(Shape a_shape, double a_x, double a_y);
    // where each charge of the group at a_place sits: by its arrangement, then moved and sized by hand (DHR-40)
    std::vector<Spot> ChargeSpots(const Arms& a_arms, Place a_place);
    std::string_view  ShieldPath(Shape a_shape);
    std::array<double, 4> ShieldBox(Shape a_shape);  // x, y, width, height of the paint grid
    std::string_view  Hex(Tincture a_t, Finish a_finish = Finish::Flat);
}
