"""Prepare the native material maps and their complete mip chains offline."""
import argparse
import json
import math
from pathlib import Path
from PIL import Image, ImageChops, ImageEnhance

ROOT = Path(__file__).resolve().parents[1] / "models" / "materials"
SIZE = 512
SURFACES = {
    "grass": ("photo-grass.rgb", 0.78, 1.12),
    "bark": ("photo-bark.rgb", 0.86, 1.10),
    "stone": ("photo-stone-runtime.rgb", 0.82, 1.09),
    "metal": ("photo-metal-runtime.rgb", 0.90, 1.13),
    "sand": ("photo-sand.rgb", 0.88, 1.04),
    "sterile-tile": ("photo-sterile-tile.rgb", 0.84, 1.13),
    "tv": ("photo-tv.rgb", 0.90, 1.08),
}


def raw(name):
    return Image.frombytes("RGB", (SIZE, SIZE), (ROOT / name).read_bytes())


def write_mips(image, name, output=ROOT):
    with (output / name).open("wb") as output:
        while True:
            output.write(image.tobytes())
            if image.width == 1:
                break
            width = image.width // 2
            image = image.resize((width, width), Image.Resampling.BOX)


def build_glass(settings, output):
    # A baked view-space environment: soft overcast sky, dark ground and
    # one broad rectangular light source. No outlines or internal glyphs.
    def smooth(x):
        x = max(0, min(1, x))
        return x * x * (3 - 2 * x)

    def sample(x, y):
        u, v = 2 * (x + .5) / SIZE - 1, 2 * (y + .5) / SIZE - 1
        # Sphere-map inverse reflection direction.
        z = 2 * (u * u + v * v) - 1
        q = 2 * math.sqrt(max(0, 1 - u * u - v * v))
        ry = v * q
        rx = u * q
        sky = smooth((ry + .22) / .46)
        horizon = math.exp(-((ry + .05) / .17) ** 2)
        softbox = math.exp(-((rx + .42) / settings['softbox_width']) ** 4 - ((ry - .60) / settings['softbox_height']) ** 4) * smooth((1 - z) * .9)
        # Pale graphite green transmitted through clear glass, restrained
        # cool-white reflection. Preserve material detail in the map itself.
        base = (34 + 176 * sky, 48 + 181 * sky, 51 + 185 * sky)
        rgb = tuple(int(max(0, min(255, c * settings['brightness'] + 36 * horizon + settings['highlight'] * softbox))) for c in base)
        facing = math.sqrt(max(0, 1-u*u-v*v))
        fresnel = (1-facing)**5
        alpha = min(1, settings['opacity'] + settings['fresnel']*fresnel + settings['highlight_opacity']*softbox + .13*horizon)
        return (*rgb, round(alpha*255))

    image = Image.new("RGBA", (SIZE, SIZE))
    image.putdata([sample(x, y) for y in range(SIZE) for x in range(SIZE)])
    write_mips(image, "glass-environment-baked.rgba", output)


def build_glass_mesh():
    """Bake the small chamfer into a centered DBM2 mesh, with oriented normals."""
    import itertools
    import math
    import struct

    half, inset = .5, .465
    vertices, normals = [], []

    def cross(a, b):
        return (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])

    def polygon(points, normal):
        n = tuple(v / math.sqrt(sum(x*x for x in normal)) for v in normal)
        a, b, c = points[:3]
        edge1 = tuple(b[i]-a[i] for i in range(3))
        edge2 = tuple(c[i]-a[i] for i in range(3))
        if sum(x*y for x, y in zip(cross(edge1, edge2), n)) < 0:
            points = points[::-1]
        for i in range(1, len(points)-1):
            for point in (points[0], points[i], points[i+1]):
                vertices.extend(point)
                normals.extend(n)

    for axis in range(3):
        u, v = [i for i in range(3) if i != axis]
        for sign in (-1, 1):
            points = []
            for a, b in ((-1,-1),(1,-1),(1,1),(-1,1)):
                p = [0.,0.,0.]
                p[axis], p[u], p[v] = sign*half, a*inset, b*inset
                points.append(p)
            normal = [0.,0.,0.]
            normal[axis] = sign
            polygon(points, normal)

    for a, b in itertools.combinations(range(3),2):
        axis = 3-a-b
        for sa, sb in itertools.product((-1,1), repeat=2):
            points = []
            for first, end in ((True,-1),(False,-1),(False,1),(True,1)):
                p = [0.,0.,0.]
                p[a] = sa*(half if first else inset)
                p[b] = sb*(inset if first else half)
                p[axis] = end*inset
                points.append(p)
            normal = [0.,0.,0.]
            normal[a], normal[b] = sa,sb
            polygon(points, normal)

    for signs in itertools.product((-1,1), repeat=3):
        points = [tuple(signs[i]*(half if i==axis else inset) for i in range(3)) for axis in range(3)]
        polygon(points, signs)
    count = len(vertices)//3
    mesh = b"DBM2"+struct.pack("<II",count,1)
    mesh += struct.pack(f"<{len(vertices)}f",*vertices)
    mesh += struct.pack(f"<{len(normals)}f",*normals)
    mesh += bytes(count*8)  # reflection coordinates are generated from normals
    mesh += struct.pack("<II4f",0,count,1,1,1,1)
    (ROOT.parent/"soul-glass.dbmesh").write_bytes(mesh)


def controls():
    # Each tuple is (default, minimum, maximum). The original defaults
    # reproduce the retained runtime assets exactly.
    result = {}
    for name, (_, saturation, brightness) in SURFACES.items():
        result[name] = {"saturation": (saturation, 0, 2),
                        "brightness": (brightness, 0.1, 2),
                        "ao": (.32, 0, 1)}
    result["plaster"] = {"detail": (.22, 0, 1), "brightness": (1., .1, 2)}
    result["glass"] = {"brightness": (1., .1, 2),
                       "opacity": (.22, 0, 1), "fresnel": (.72, 0, 1),
                       "highlight": (142., 0, 255),
                       "highlight_opacity": (.55, 0, 1),
                       "softbox_width": (.33, .05, 1),
                       "softbox_height": (.22, .05, 1)}
    return result


def asset_name(material):
    if material == "glass":
        return "glass-environment-baked.rgba"
    if material == "plaster":
        return "plaster-baked.rgb"
    return f"photo-{material}-baked.rgb"


def bake(material, settings, output):
    if material in SURFACES:
        source, _, _ = SURFACES[material]
        image = ImageEnhance.Color(raw(source)).enhance(settings["saturation"])
        image = ImageEnhance.Brightness(image).enhance(settings["brightness"])
        ao = raw(f"photo-{material}-orm.rgb").getchannel("R")
        ao = Image.blend(Image.new("L", image.size, 255), ao, settings["ao"])
        image = ImageChops.multiply(image, ao.convert("RGB"))
        write_mips(image, asset_name(material), output)
    elif material == "plaster":
        stone = raw("photo-stone-runtime.rgb").convert("L").convert("RGB")
        plaster = Image.blend(Image.new("RGB", stone.size, (231, 227, 219)),
                              stone, settings["detail"])
        plaster = ImageEnhance.Brightness(plaster).enhance(settings["brightness"])
        write_mips(plaster, asset_name(material), output)
    else:
        build_glass(settings, output)


def main():
    catalog = controls()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--describe", action="store_true", help="Print material controls as JSON")
    parser.add_argument("--material", choices=catalog)
    parser.add_argument("--set", action="append", default=[], metavar="NAME=VALUE")
    parser.add_argument("--output", type=Path, help="Preview material directory")
    args = parser.parse_args()
    if args.describe:
        print(json.dumps({name: {"file": asset_name(name),
                                 "source_inputs": ([SURFACES[name][0], f"photo-{name}-orm.rgb"]
                                                   if name in SURFACES else
                                                   ["photo-stone-runtime.rgb"] if name == "plaster" else []),
                                 "resolution": SIZE, "mip_levels": 10,
                                 "parameters": {key: dict(zip(("default", "min", "max"), value))
                                                for key, value in spec.items()}}
                          for name, spec in catalog.items()}, indent=2))
        return
    if args.set and (not args.material or not args.output):
        parser.error("parameter overrides require --material and --output")
    if args.material and not args.output:
        parser.error("single-material preview requires --output")
    output = args.output or ROOT
    output.mkdir(parents=True, exist_ok=True)
    materials = [args.material] if args.material else list(catalog)
    for material in materials:
        settings = {key: value[0] for key, value in catalog[material].items()}
        for item in args.set:
            key, sep, raw_value = item.partition("=")
            if not sep or key not in settings:
                parser.error(f"unknown parameter: {item}")
            try:
                value = float(raw_value)
            except ValueError:
                parser.error(f"invalid value: {item}")
            _, low, high = catalog[material][key]
            if not math.isfinite(value) or not low <= value <= high:
                parser.error(f"{key} must be in [{low}, {high}]")
            settings[key] = value
        bake(material, settings, output)
        print(json.dumps({"material": material, "path": str(output / asset_name(material)),
                          "parameters": settings}))
    if not args.material and not args.output:
        build_glass_mesh()


if __name__ == "__main__":
    main()
