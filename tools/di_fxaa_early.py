# di-nx (2026-12-16, t36): FXAA early exit for the game's post shader PS B182DF781B6B66B2 (FXAA 360 console + glow + blur
# + desaturate, 1200x720, 2.89 ms a frame in t34, rank 2). The game's FXAA has no early exit: every pixel does the 4
# corner fetches, then 4 edge fetches along the direction, then the centre. Where the 4 corner lumas are within
# max(1/128, max*1/8) (FXAA console's own test, lower thresholds) the pixel takes the centre colour and the 4 edge
# fetches (and their decode) are skipped in a branch. NOT exact (low-contrast pixels lose the softening; where the
# corners are equal the original result is the centre already). DI_GLSL_FXAA_EARLY=1 only; variables found by shape.
import os
import re

# t37 (2026-12-16): the 30 variants of the same FXAA + glow pass (B182 at the cabin, B3A6 at the t36 spot ...), found
# by running apply() over every PS of glsl_opt (the shape match is the guard).
FXAA_EARLY_PS = {
    '14A6F3870275AEF1',
    '23B58E65BD4785F6',
    '24E12567D61782DF',
    '39BB45926393A340',
    '3F7ACAC5E5190B05',
    '4EBD238C173F66BD',
    '518CDD93942BAE8F',
    '560722A70FAEA389',
    '5913185CE9161548',
    '60C402892ED7CCD9',
    '6124CF5F9CBD67EA',
    '615F26C2FF1868B5',
    '68C78F0C84AECF35',
    '6E5E63C836D6C7AB',
    '7219702E7B6A104C',
    '7386F997BAB09234',
    '82245910A0CFCD43',
    '8EA815C9973C75AE',
    '925F4BEFCCE1DDA8',
    'A0C1218DD33764A4',
    'B182DF781B6B66B2',
    'B3A64DC04E1B81B1',
    'C1D82665CF572446',
    'C21B865F9D9F3D17',
    'C4EBBDAC6A710799',
    'C6890E766D39C6AA',
    'C718CA175D4D1123',
    'CF39C91F3AF5797D',
    'E65774C06418B1E7',
    'EF2A2C8434265266',
}
_FETCH = re.compile(r'^    vec4 (_\d+) = textureLod\(dk_tex_b0, ([^,]+), 0\.0\);$', re.M)
_LUMA4 = re.compile(r'^    vec4 _\d+ = vec4\((_\d+), (_\d+), (_\d+), (_\d+)\);$', re.M)
_SEL = re.compile(r'^    vec3 (_\d+) = mix\((_\d+)\.xyz, (_\d+)\.zyx, equal\((_\d+)\.www, vec3\(0\.0\)\)\)\.xyz;$', re.M)
_CENTRE_LUMA = re.compile(r'^    float _\d+ = dot\((_\d+)\.zxy, _\d+\);$', re.M)
_DECL = re.compile(r'^    ((?:vec[234]|float|uint|int|bool|uvec[234]|ivec[234]|bvec[234]))\s+(_\d+)( = |;)', re.M)


def apply(text, name=None):
    if os.environ.get('DI_GLSL_FXAA_EARLY') != '1' or name is None or name.upper() not in FXAA_EARLY_PS:
        return text
    f = list(_FETCH.finditer(text))
    if len(f) != 9:
        return text
    corners, edges, centre = f[:4], f[4:8], f[8]
    if any('TEXCOORD1' not in m.group(2) for m in corners) or 'TEXCOORD' in ''.join(m.group(2) for m in edges):
        return text
    lm = [m for m in _LUMA4.finditer(text) if corners[3].end() < m.start() < edges[0].start()]
    sel = [m for m in _SEL.finditer(text) if m.start() > centre.end()]
    cl = [m for m in _CENTRE_LUMA.finditer(text) if m.start() > centre.end()]
    if len(lm) != 1 or len(sel) != 1 or not cl:
        return text
    l = lm[0].groups()
    centre_col = cl[0].group(1)
    a, b = edges[0].start(), centre.start()
    region = text[a:b]
    # Hoist the top-level declarations of the region so the code after it still sees them (zero when skipped).
    hoist = []
    def undecl(m):
        hoist.append(f'    {m.group(1)} {m.group(2)} = {m.group(1)}(0);\n')
        return f'    {m.group(2)} = ' if m.group(3) == ' = ' else '    // hoisted ' + m.group(2) + ';'
    region = _DECL.sub(undecl, region)
    region = ''.join('    ' + ln if ln.strip() else ln for ln in region.splitlines(True))
    flat = (f'    float dk_fx_max = max(max({l[0]}, {l[1]}), max({l[2]}, {l[3]}));\n'
            f'    float dk_fx_min = min(min({l[0]}, {l[1]}), min({l[2]}, {l[3]}));\n'
            f'    bool dk_fx_flat = (dk_fx_max - dk_fx_min) < max(0.0078125, dk_fx_max * 0.125);\n')
    new_region = flat + ''.join(hoist) + '    SPIRV_CROSS_BRANCH\n    if (!dk_fx_flat)\n    {\n' + region + '    }\n'
    text = text[:a] + new_region + text[b:]
    s = _SEL.search(text, a + len(new_region))
    old = s.group(0)
    newl = old.replace(f'vec3 {s.group(1)} = mix(', f'vec3 {s.group(1)} = dk_fx_flat ? {centre_col}.xyz : mix(', 1)
    return text.replace(old, newl, 1)
