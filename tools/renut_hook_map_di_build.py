#!/usr/bin/env python3
"""di-nx (2026-12-10): writes tools/renut_hook_map_di.txt (LP2's format) from the worksheet out/hooks/map_draft.txt
(tools/renut_hook_map_di_draft.py: every non-state hook line, LP2's hand map, the LP2 -> DI pair, LP3, the xdk_sigmatch
union lead) and the hand-read entries in HAND below (each read in DI's image with tools/di_d3d_lib.py / ppc_dis.py).

Rule for lines not in HAND: the LP2 -> DI pair (out/hooks/pairs_lp2_di.txt: align / shape / caller_of / callee_of from
already-placed neighbours) when there is one, noting whether the sigmatch union agrees (no line has the two disagreeing).
State hooks (Set/GetRenderStateHook<N>, Set/GetSamplerStateHook<N>) are not listed: tools/renut_hook_remap_di.py takes
them from DI's state tables (render 0x832EBB88 x101, sampler 0x832EC048 x20).

  python -I tools/renut_hook_map_di_build.py
"""
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DRAFT = os.path.join(ROOT, 'out', 'hooks', 'map_draft.txt')
OUT = os.path.join(ROOT, 'tools', 'renut_hook_map_di.txt')
HOOKS = os.path.join(ROOT, 'app', 'src', 'renut_engine', 'gpu', 'd3d', 'hooks')

# kat -> (DI or '-', evidence). Evidence starting with '=Handler ' swaps the handler.
HAND = {
    # Device / creation / presentation
    '824D01C8': ('83142BE8', 'D3DDevice_AddRef: by hand: lwarx/stwcx. increments device+60 and returns the count; sigmatch lp3 lead agrees'),
    '824E6410': ('83143478', 'D3DDevice_GetDeviceCaps: by hand: memcpy 304 bytes from D3DCAPS9 0x82048098; sigmatch lp3 lead agrees (linked here, unlike LP2)'),
    '824D0368': ('83142C10', 'D3DDevice_Release: sigmatch lp3 lead; LP2 826B4F58 shape; calls Uninitialize 83154408 and frees'),
    '8225D1D0': ('8314A500', 'D3DDevice_BlockOnFence (public): by hand: takes the global device (0x820005D8/DC by process type) and calls CDevice_BlockOnFence 8314A3E8(dev, fence, 6, 0, 0), as LP3 (type 6)'),
    '8263D4B8': ('83146430', 'D3DResource_GetDevice: by hand: global device, AddRef 83142BE8, stw to *r4 (the handler exactly)'),
    '82BC8078': ('-', 'D3D_IsFusion: not found (no candidate in the D3D range)'),
    '824E9428': ('8314CB50', 'D3DDevice_Present: by hand: call order as LP2 826AA228 (Sync 8314C098, SetRenderTarget 8313FED0, Resolve 83152260, KickOff 8314B568, Swap 8314C4C8)'),
    '8255A200': ('-', 'D3D_CDevice_BeginRingManual: not found (LP2 neither)'),
    '82640818': ('-', 'D3DDevice_BeginCommandBuffer: not proved; 8314E8B0 (342 insns, game caller 82775F40, BlockOnFence, memset, SetSurfaceClip 8313CED8) is a candidate only'),
    '82640DE8': ('-', 'D3DDevice_EndCommandBuffer: not found'),
    '821F1A78': ('-', 'D3DDevice_RunCommandBuffer: not found'),
    '826411C0': ('-', 'D3DDevice_SetCommandBufferPredication: not found'),
    '824E0518': ('8314B818', 'D3DDevice_BlockUntilIdle: by hand: KickOff if full, packet 1480 / 0x20000, BlockOnFence(dev, +11036, 4, 0, 0), spin on +11140; matches LP3 823DA8E8 (packet 1480, type 4, spin +11152); 10 internal callers'),
    # Draw / clear / resolve
    '824D92B8': ('83148F50', 'D3DDevice_BeginVertices: by hand: writes the ring end to +13716 (N&B 13444 -> LP2 13652 -> +64); only caller the game, 8272E258'),
    '8263ED90': ('83148F40', 'D3DDevice_EndVertices (the base\'s EndIndexedVertices line; its handler is the EndVertices one, state.cpp:257): by hand: reads +13716; keep ON with BeginVertices (dmc_devil DMC-02)'),
    '824F12B8': ('83152260', 'D3DDevice_Resolve (public): by hand: Present 8314CC00 calls it; it calls the internal 83151110 with r6=r7=0 inserted (the 9407 split); the internal has no other caller, so no raw hook is needed'),
    '824DA9C0': ('-', 'D3DDevice_DrawIndexedTessellatedVertices: not proved; candidates 8314F970 (264 insns, caller 827233D8) and 8314FD90 (408, caller 82776020)'),
    '824D9758': ('-', 'D3DDevice_DrawVerticesUP: not linked (BeginVertices\' only caller is the game; LP3\'s DrawVerticesUP calls BeginVertices)'),
    '8263F2B8': ('-', 'D3DDevice_DrawIndexedVerticesUP: not linked'),
    '82246798': ('-', 'D3DDevice_BeginTiling: not linked (no caller of SetViewport+ClearF+Resolve in LP2 826B1F58\'s shape; ClearF 8314DDA8 called only by Clear)'),
    '821E17C0': ('-', 'D3DDevice_EndTiling: not linked (Resolve has 3 callers: game 82776818, Present, blit 83159768)'),
    '824EFBC8': ('-', 'D3DDevice_BeginTiling raw (LP2 826B1F58): not linked'),
    '824F0150': ('-', 'D3DDevice_EndTiling raw (LP2 826B25B8): not linked'),
    '82237FE8': ('-', 'D3DDevice_BeginExport: not found'),
    '82237D80': ('-', 'D3DDevice_EndExport: not found'),
    # State
    '824D4CD8': ('83148A00', 'D3DDevice_SetShaderGPRAllocation: by hand: vs==0 && ps==0 -> 64/64, flags&1, rlwimi into +11048; the game calls (dev, 0, 0, 0); 13 callers'),
    '824E67C8': ('831438F0', 'D3DDevice_SetScreenExtentQueryMode: by hand: rlwimi r4 into bits 12-13 of +11044 (native Insert(..,12,2)), register 0xF01; callers 8313FA40 and InitializeApiState'),
    '824DE3C0': ('-', 'D3D_ResetAllState: left in the guest (as LP2): candidate 8314DFA0 writes ~20 device defaults besides the 5 pending words; native::ResetAllState only sets the pending words'),
    '82634B90': ('-', 'D3D_InvalidateConstants: candidate 83142E10 (dev, r4: EVENT_WRITE, r4==1 -> packet 1480) has another form than Katamari\'s; base keeps it unhooked'),
    '82636EC8': ('83140538', 'D3DDevice_SetRenderTarget_Thunk: by hand: one instruction, b 8313FED0 (SetRenderTarget); 6 game call sites'),
    '82636ED0': ('8313F7C0', 'D3DDevice_GetRenderTarget: by hand: lwzx device+(3172+index)*4 (RTs at +12688), resource AddRef 831463B8, returns it'),
    '82636F10': ('8313F808', 'D3DDevice_GetDepthStencilSurface: by hand: lwz +12704, AddRef, returns it'),
    '82244B18': ('-', 'D3DDevice_GetViewport: not found (no small D3D function copies device fields > 10000 to r4)'),
    '826370E8': ('-', 'D3DDevice_SetClipPlane: not found'),
    '82637138': ('-', 'D3DDevice_SetVertexFetchConstant: not found (8313F9E8, one game caller, unidentified)'),
    '826374B0': ('83148400', 'D3DDevice_SetVertexShaderConstantI: by hand: stores at device+(2535+start)*4+4 = 10144+4*start, r5 data, r6 count, dirty bit at +32'),
    '82637500': ('83148458', 'D3DDevice_SetPixelShaderConstantI: by hand: same body, base 2551 (+64 bytes); VS/PS order by layout, not proved apart'),
    # Shaders
    '8263FBD0': ('-', 'D3DVertexShader_Bind: not found (LP3 823E73D0, flags form)'),
    # Resources
    '824DB210': ('831471D0', '=LockResource_unused_hook D3D_LockResource: LP2 826BB720 shape 1.00; second argument unused (11164+ form): see out/hooks/arg_regs_di.txt'),
    '824D1918': ('83141888', '=D3D_LockSurface_unused_hook D3D_LockSurface: LP2 826B9A48 shape 1.00; second argument unused: see out/hooks/arg_regs_di.txt'),
    '824D19E0': ('83141960', '=D3D_Lock2DSurface_unused_hook D3D_Lock2DSurface: LP2 826B9B20 shape 1.00; second argument unused: see out/hooks/arg_regs_di.txt'),
    '824D0700': ('831406A0', 'D3DSurface_UnlockRect: by hand; sigmatch lp3 lead agrees'),
    '824DB870': ('83147630', 'D3DIndexBuffer_Lock: sigmatch lp2 lead; checked by hand'),
    '824D1A70': ('831419F0', 'D3D_Lock3DSurface: by hand'),
    '8263E958': ('831421B0', 'D3DArrayTexture_LockRect: by hand (the union lead 823A0000 MULTI is wrong)'),
    '824D2148': ('831420D0', 'D3DLineTexture_LockRect: by hand (the lp3 lead 831391B8 is a XamEnumerate wrapper)'),
    '824D25B8': ('83142580', 'D3DSurface_LockRect: by hand'),
    '824D2620': ('831425F0', 'D3DVolume_LockBox: by hand'),
    '8263EA48': ('83142288', 'D3D_Lock3DSurface_Thunk: by hand'),
    '8263E970': ('831420F0', 'D3D_Get2DSurfaceDesc_Thunk: by hand (the union lead 823A0000 is wrong)'),
    '8263E978': ('831421D0', 'D3D_Get3DSurfaceDesc_Thunk: by hand (the union lead 823A0000 is wrong)'),
    '824D2080': ('83142008', 'D3DBaseTexture_GetLevelCount: sigmatch both; checked by hand'),
    '8263E960': ('83140678', 'D3DArrayTexture_GetArraySize: by hand'),
    '824D2160': ('831420F8', 'D3DCubeTexture_GetCubeMapSurface: by hand'),
    '824D2228': ('831421D8', 'D3DVolumeTexture_GetVolumeLevel: by hand'),
    '824A3D40': ('-', 'D3DDevice_SetTexture_Inline: Katamari\'s inlined copy in its own game code, does not apply'),
}

LINE = re.compile(r'^(\S+) (\S+)\s+(\S+)\s+(\S+) (\S+)\s+LP2=(\S+)\s+DI=(\S+)\s+(.*?)LP3=(\S+)\s+U=(.*?) \| ?(.*)$')
SECTION = {'device.cpp': 'Device, creation, presentation, ring, fences', 'draw.cpp': 'Draw, clear, resolve',
           'state.cpp': 'State (non-table)', 'shader.cpp': 'Shaders', 'resource.cpp': 'Resources'}


def file_of_hooks():
    where = {}
    for name in sorted(os.listdir(HOOKS)):
        if name.endswith('.cpp'):
            for line in open(os.path.join(HOOKS, name), encoding='utf-8', errors='replace'):
                m = re.search(r'BANJO_RENUT_(?:UNHOOKED_)?HOOK\w*\(sub_([0-9A-F]{8})', line)
                if m and 'StateHook<' not in line:
                    where.setdefault(m.group(1), name)
    return where


def main():
    where = file_of_hooks()
    rows = []
    for line in open(DRAFT, encoding='utf-8-sig'):
        f = line.split()
        kat = f[0]
        m = LINE.match(line.rstrip('\n'))
        if m:
            _, on, kind, name, handler, lp2, di, meth, lp3, u, why = m.groups()
        else:  # raw lines
            on, kind, name, lp2, di, meth, u = f[1], f[2], '(raw)', '-', '?', '', '-'
        if kat in HAND:
            tgt, ev = HAND[kat]
            src = 'hand'
        elif di != '?':
            tgt = di
            ua = u.split()[0] if u.strip() else '-'
            agree = 'sigmatch %s agrees' % u.split()[1] if ua == di and len(u.split()) > 1 else 'no sigmatch lead'
            ev = '%s: LP2 %s, paired by %s; %s' % (name, lp2, ' '.join(meth.split()), agree)
            src = 'pair+sig' if ua == di else 'pair'
        else:
            tgt, ev, src = '-', '%s: UNRESOLVED (no pair, no lead)' % name, 'none'
        rows.append((where.get(kat, 'other'), kat, tgt, ev, src, on))
    used = {}
    for _, kat, tgt, ev, _, _ in rows:
        if tgt != '-':
            if tgt in used:
                raise SystemExit('collision: %s and %s -> %s' % (used[tgt], kat, tgt))
            used[tgt] = kat
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fo:
        fo.write('# di-nx (2026-12-10): Renut\'s Direct3D hooks placed in Dead Island (XDK 2.0.20500, D3D9 without LTCG).\n'
                 '# One line per hook: <the hook line\'s address now in the tree (Beautiful Katamari\'s, XDK 5632)> <DI address or -> <evidence>.\n'
                 '# Format: lp2-nx tools/renut_hook_map_lp2.txt. Read by tools/renut_hook_remap_di.py before the state tables (render\n'
                 '# 0x832EBB88 x101, sampler 0x832EC048 x20, {getter, setter, default}, read only by InitializeApiState 0x831538F8).\n'
                 '# Written by tools/renut_hook_map_di_build.py. Evidence: "paired by align/shape/caller_of/callee_of" = tools/renut_pair_lp2_di.py\n'
                 '# against LP2 (XDK 9328, its hand map), score; "sigmatch both/lp2/lp3" = xdk_sigmatch leads (out/hooks/union.txt);\n'
                 '# "by hand" = read in DI\'s image (tools/di_d3d_lib.py, tools/ppc_dis.py). `=Handler` swaps the handler. DI\'s D3D: 0x83138000-0x83160000.\n'
                 '#\n'
                 '# UNPROVED (applied to app/src 2026-12-11, no build/console test yet):\n'
                 '#   - VS/PS SetShaderConstantI 83148400/83148458: same body, told apart only by the base (2535 VS, 2551 PS = XDK layout order).\n'
                 '#   - Pairs below 0.90 with no sigmatch lead: XenonGpu_Initialize 0.83, SetRingBufferParameters 0.89, Swap 0.89,\n'
                 '#     D3DResource_Destroy 0.81, GetSubresourceLayout 0.85 (each still the best and only candidate in its caller/callee set).\n'
                 '#   - DrawIndexedTessellatedVertices left unhooked: candidates 8314F970 / 8314FD90, neither proved.\n'
                 '#   - Device offsets by range only (no instruction read): clear/resolve 13436/13448/13464/13468 (see out/hooks/RELATORIO.md).\n'
                 '#   - Private words 0x2A80+ moved +128 by hand in app/src (counts: LP2 10896/10908/10940 = DI 11024/11036/11068).\n')
        for sec in ('device.cpp', 'draw.cpp', 'state.cpp', 'shader.cpp', 'resource.cpp', 'other'):
            part = [r for r in rows if r[0] == sec and r[2] != '-']
            if part:
                fo.write('#\n# %s\n' % SECTION.get(sec, sec))
                for _, kat, tgt, ev, _, _ in part:
                    fo.write('%s  %s  %s\n' % (kat, tgt, ev))
        fo.write('#\n# Not found or not linked (listed, not guessed)\n')
        for _, kat, tgt, ev, _, _ in rows:
            if tgt == '-':
                fo.write('%s  -         %s\n' % (kat, ev))
    import collections
    c = collections.Counter(r[4] if r[2] != '-' else 'off' for r in rows)
    print('lines %d: %s -> %s' % (len(rows), dict(c), OUT))


if __name__ == '__main__':
    main()
