"""Prepare the native material maps and their complete mip chains offline."""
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


def write_mips(image, name):
    with (ROOT / name).open("wb") as output:
        while True:
            output.write(image.tobytes())
            if image.width == 1:
                break
            width = image.width // 2
            image = image.resize((width, width), Image.Resampling.BOX)


def build_glass():
    # A baked view-space environment: soft overcast sky, dark ground and
    # one broad rectangular light source. No outlines or internal glyphs.
    import math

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
        softbox = math.exp(-((rx + .42) / .33) ** 4 - ((ry - .60) / .22) ** 4) * smooth((1 - z) * .9)
        # Pale graphite green transmitted through clear glass, restrained
        # cool-white reflection. Preserve material detail in the map itself.
        base = (34 + 176 * sky, 48 + 181 * sky, 51 + 185 * sky)
        rgb = tuple(int(max(0, min(255, c + 36 * horizon + 142 * softbox))) for c in base)
        facing = math.sqrt(max(0, 1-u*u-v*v))
        fresnel = (1-facing)**5
        alpha = min(1, .22 + .72*fresnel + .55*softbox + .13*horizon)
        return (*rgb, round(alpha*255))

    image = Image.new("RGBA", (SIZE, SIZE))
    image.putdata([sample(x, y) for y in range(SIZE) for x in range(SIZE)])
    write_mips(image, "glass-environment-baked.rgba")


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


def main():
    for name, (source, saturation, brightness) in SURFACES.items():
        image = ImageEnhance.Color(raw(source)).enhance(saturation)
        image = ImageEnhance.Brightness(image).enhance(brightness)
        ao = raw(f"photo-{name}-orm.rgb").getchannel("R")
        # Fold a restrained AO contribution into compatibility albedo.
        # The PBR path continues using the original albedo and ORM.
        ao = Image.blend(Image.new("L", image.size, 255), ao, .32)
        image = ImageChops.multiply(image, ao.convert("RGB"))
        write_mips(image, f"photo-{name}-baked.rgb")
    # Fine plaster texture derived from the retained CC0 stone detail.
    # Keep wall color controlled by the existing seeded facade palette.
    stone = raw("photo-stone-runtime.rgb").convert("L").convert("RGB")
    plaster = Image.blend(Image.new("RGB", stone.size, (231, 227, 219)), stone, .22)
    write_mips(plaster, "plaster-baked.rgb")
    build_glass()
    build_glass_mesh()


if __name__ == "__main__":
    main()
