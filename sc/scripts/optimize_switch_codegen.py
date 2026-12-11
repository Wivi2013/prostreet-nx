import hashlib
import re


def stage_render_worker_vmx(source):
    function = b"DEFINE_REX_FUNC(sub_8226AF50) {\n"
    normalized = source.replace(b"\r\n", b"\n")
    prefix, body = normalized.split(function, 1)
    body, suffix = body.split(b"\n}\n", 1)
    entry = b"loc_8226AFCC:\n"
    exit_branch = b"\t// beq cr6,0x8226b320\n"
    before, rest = body.split(entry, 1)
    block, after = rest.split(exit_branch, 1)
    digest = hashlib.sha256(block).hexdigest()
    if digest == "112742859d2dc4e71d68464e9c5a2db2a6b0e7b46cc337d6c7030e404ead0c0a":
        return source
    if digest != "c9aca05db1ab71df2c32453fdd5f59fe44460a546c697d14dcfd72a4fd09e8e7":
        raise ValueError("Render worker VMX block changed. Review sub_8226AF50 before staging.")
    registers = [f"v{i}".encode() for i in range(14)] + [b"v62", b"v63"]
    locals_pattern = rb"\bctx\.(v(?:[0-9]|1[0-3]|62|63))\b"
    declarations = b"".join(b"\t\tPPCVRegister " + reg + b";\n" for reg in registers)
    rewritten = re.sub(locals_pattern, rb"\1", block)
    rewritten = b"".join(b"\t" + line for line in rewritten.splitlines(keepends=True))
    writeback = b"".join(b"\t\tctx." + reg + b" = " + reg + b";\n" for reg in registers)
    staged = (prefix + function + before + entry + b"\t{\n" + declarations
              + rewritten + writeback + b"\t}\n" + exit_branch + after + b"\n}\n" + suffix)
    if b"\r\n" in source:
        staged = staged.replace(b"\n", b"\r\n")
    return staged


def stage_render_worker_dispatch(source, function):
    dispatch = b"DEFINE_REX_FUNC(sub_82279E30) {"
    if function == dispatch:
        entry = b"\t// lwz r11,0(r31)\n"
        end = b"\t// subf r9,r3,r9\n"
        expected = "cd9e4b62f1446d9a49d96d2f24d0f1db0672732d68fa1de428e53d4a3f035ea0"
        optimized = "7994150d9c4f720bdad16c6b995f7bea1be77322c0290c5901266c1ed2917062"
    else:
        entry = b"loc_82279B8C:\n"
        end = b"\t// lwz r11,-8(r31)\n"
        expected = "245bdb3773ff903726ce4895365053c2979e14c5e5ca057db9a47ea1429d38dd"
        optimized = "159d8b61cd27db665badc75b9ddbac56a67ae5c050040ff9619e471811f5d2c8"

    normalized = source.replace(b"\r\n", b"\n")
    prefix, tail = normalized.split(function, 1)
    body, suffix = tail.split(b"\n}\n", 1)
    header, after = body.split(end, 1)
    if function == dispatch and entry not in header:
        entry = b"\t(void)REX_LOAD_U32(r31.u32 + 0);\n"
    before, block = header.split(entry, 1)
    block = entry + block
    digest = hashlib.sha256(block).hexdigest()
    if digest == optimized:
        return source
    if digest != expected:
        raise ValueError(f"Render worker dispatch input changed in {function.decode()}")

    if function == dispatch:
        replacement = (b"\t(void)REX_LOAD_U32(r31.u32 + 0);\n"
                       b"\t(void)REX_LOAD_U32(r31.u32 + 12);\n"
                       b"\tconst uint32_t draw_flags = REX_LOAD_U32(r31.u32 + 4);\n"
                       b"\tconst uint32_t state_flags = REX_LOAD_U8(r31.u32 + 104);\n"
                       b"\tctx.r11.u64 = state_flags | (draw_flags & 0x20000000u);\n"
                       b"\t// lwz r3,8(r31)\n" + block.split(b"\t// lwz r3,8(r31)\n", 1)[1])
    else:
        replacement = (entry + b"\t{\n"
                       b"\t\tconst uint32_t next_index = REX_LOAD_U32(r31.u32);\n"
                       b"\t\tif (r30.u32 > 1) {\n"
                       b"\t\t\tconst uint32_t next_draw = r29.u32 + 4u + next_index * 196u;\n"
                       b"\t\t\t__builtin_prefetch(REX_RAW_ADDR(next_draw), 0, 3);\n"
                       b"\t\t\t__builtin_prefetch(REX_RAW_ADDR(next_draw + 104u), 0, 3);\n"
                       b"\t\t\t__builtin_prefetch(REX_RAW_ADDR(next_draw + 188u), 0, 3);\n"
                       b"\t\t}\n"
                       b"\t}\n"
                       b"\tctx.r10.s64 = r29.s64 + 4;\n")

    staged = prefix + function + before + replacement + end + after + b"\n}\n" + suffix
    if b"\r\n" in source:
        staged = staged.replace(b"\n", b"\r\n")
    return staged


def stage_render_worker_state(source):
    function = b"DEFINE_REX_FUNC(sub_82269EC8) {"
    normalized = source.replace(b"\r\n", b"\n")
    prefix, tail = normalized.split(function, 1)
    body, suffix = tail.split(b"\n}\n", 1)
    call = rb"\t(?:__imp__)?(sub_[0-9A-F]{8}\(ctx, base\);)\n"
    canonical = re.sub(call, rb"\t\1\n", body)
    digest = hashlib.sha256(canonical).hexdigest()
    if digest == "11015e7f42920bfc3239de14dcc7352f9e589fe5d3a222a04a8e6992c8d991f7":
        return source
    if digest != "44d7bd4c53ec4cfc0ec133d75ee7ab946b03e94ea06a6e4cc23e49ca99fbd4e3":
        raise ValueError("Render worker state input changed in sub_82269EC8")

    body = re.sub(rb"\bctx\.r11\b", b"r11", body)
    prologue = b"\tREX_FUNC_PROLOGUE();\n"
    body = body.replace(prologue, prologue + b"\tPPCRegister r11 = ctx.r11;\n", 1)
    body = re.sub(call, lambda m: b"\tctx.r11 = r11;\n" + m[0] + b"\tr11 = ctx.r11;\n", body)
    body = body.replace(b"\treturn;", b"\tctx.r11 = r11;\n\treturn;", 1)
    staged = prefix + function + body + b"\n}\n" + suffix
    if b"\r\n" in source:
        staged = staged.replace(b"\n", b"\r\n")
    return staged


def optimize_generated_sources(directory):
    transforms = {
        b"sub_8226AF50": stage_render_worker_vmx,
        b"sub_82279E30": stage_render_worker_dispatch,
        b"sub_82279B38": stage_render_worker_dispatch,
        b"sub_82269EC8": stage_render_worker_state,
    }
    pending = {}
    found = set()
    for path in sorted(directory.glob("nfsps_recomp.*.cpp")):
        original = path.read_bytes()
        staged = original
        for name, transform in transforms.items():
            marker = b"DEFINE_REX_FUNC(" + name + b") {"
            if marker not in staged:
                continue
            if name in found or staged.count(marker) != 1:
                raise ValueError(f"Duplicate Switch codegen target {name.decode()} in {path.name}")
            try:
                if transform is stage_render_worker_dispatch:
                    staged = transform(staged, marker)
                else:
                    staged = transform(staged)
            except ValueError as error:
                raise ValueError(f"Unexpected codegen for {name.decode()} in {path.name}: {error}") from error
            found.add(name)
        if staged != original:
            pending[path] = staged

    missing = transforms.keys() - found
    if missing:
        names = ", ".join(name.decode() for name in sorted(missing))
        raise ValueError(f"Switch codegen did not emit required functions: {names}")

    for path, contents in pending.items():
        path.write_bytes(contents)
