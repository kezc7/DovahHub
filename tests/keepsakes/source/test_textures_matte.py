"""DKS-45: Keepsakes' wood reads as the game's own house wood, not glossy and lit up. The textures are drawn by
tools/keepsakes/texture/make_textures.py; this checks what it draws against what was measured from the game's own textures
(the farmhouse walls and posts: a grey-brown of luminance 69 to 79 of 255, normal maps whose alpha, the specular
mask, averages 15 to 21 of 255 on wood and 51 on iron). Run from the repository root:
python -m unittest discover -s tests/source"""
import importlib.util
import pathlib
import unittest

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("make_textures", ROOT / "tools" / "keepsakes" / "texture" / "make_textures.py")
textures = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(textures)


def luminance(rgb):
    return float(((rgb * 255) @ np.array([0.2126, 0.7152, 0.0722])).mean())


class Matte(unittest.TestCase):
    def test_the_wood_is_as_dark_as_the_games_house_wood(self):
        for name in ("oak", "plaque"):
            rgb, _ = textures.TEXTURES[name][0]()
            self.assertTrue(60 <= luminance(rgb) <= 85, f"{name}: luminance {luminance(rgb):.1f}, the game's house wood is 69 to 79")
            r, g, b = (rgb * 255).reshape(-1, 3).mean(axis=0)
            self.assertLess(r - b, 30, f"{name}: ({r:.0f}, {g:.0f}, {b:.0f}) is orange, not weathered grey-brown oak")

    def test_only_the_iron_has_a_sheen(self):
        for name, (draw, strength, specular) in textures.TEXTURES.items():
            normal = textures.normal_map(draw()[1], strength, specular)
            alpha = float(normal[..., 3].mean() * 255)
            if name == "forged_iron":
                self.assertTrue(30 <= alpha <= 60, f"{name}: specular mask {alpha:.0f}, the game's iron is 51")
            else:
                self.assertLessEqual(alpha, 22, f"{name}: specular mask {alpha:.0f}, the game's wood is 15 to 21")

    def test_the_grain_shows_in_the_normal_map(self):
        for name in ("oak", "plaque"):
            draw, strength, specular = textures.TEXTURES[name]
            normal = textures.normal_map(draw()[1], strength, specular)
            tilt = float(np.degrees(np.arccos(np.clip(normal[..., 2] * 2 - 1, -1, 1))).mean())
            self.assertGreater(tilt, 2.0, f"{name}: the normal map is flat ({tilt:.1f} degrees on average), no grain to see")


if __name__ == "__main__":
    unittest.main()
