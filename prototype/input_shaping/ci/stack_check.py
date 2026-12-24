#!/usr/bin/env python3
"""Stack use of the whole firmware from the compiler's own numbers, also on paths no simulator run takes.

    stack_check.py <build directory> [target]        (target: MK3S_lang_base)

Links the target of an already built directory once more, with GCC's stack usage and call graph output. The
code must come out the same as in the build, so the numbers are those of the firmware itself. Prints Markdown:
the largest stack frames and the deepest path under main and under every interrupt.

Fails when a function's own frame is above FRAME_MAX or its limit in ALLOWED, and when a function outside
UNBOUNDED has a frame whose size is only known at run time (a variable-length array).

The paths are only reported. They are upper bounds, some cannot happen (CUT leaves out the known ones), and yet
they miss something: calls through pointers (LCD menus, the assembler interrupts of event stepping) are not
followed, library and assembler functions count 0 B, a recursion is counted once.
"""
import glob
import os
import re
import shlex
import subprocess
import sys
import tempfile

FRAME_MAX = 300
# Large frames that are known, with a little room for another compiler version. Before raising a limit or
# adding a function, look at where it is called from: its frame comes on top of its callers'.
ALLOWED = {
    'bgcode_convert': 480,            # M1100, checks the room below it before it starts
    'dynamic_circle': 480,            # M45 only, called from the main loop's G-code
    'temp_comp_interpolation': 340,   # G80 with the PINDA temperature calibration (#219: was 675)
}
UNBOUNDED = set()                     # none; M20's list of nested folders was one (#241)
# Calls (caller, callee) that cannot happen on the way of the deepest path.
CUT = {
    ('checkautostart', 'mount'),      # from a running command only at the end of an SD print: the card is mounted
}


def link_with_stack_info(build, target, out):
    """Links target into out. Returns the ELF of the build and the new one."""
    text = subprocess.check_output(['ninja', '-C', build, '-t', 'commands', target], text=True)
    line = [l for l in text.splitlines() if '-Wl,-Map=' in l][-1]
    # ninja's link rule is ": && <link> && <post-build steps>"
    args = shlex.split(line)
    args = args[args.index('&&') + 1:]
    args = args[:args.index('&&')] if '&&' in args else args
    elf = args[args.index('-o') + 1]
    new = os.path.join(out, 'firmware.elf')
    args[args.index('-o') + 1] = new
    args = ['-Wl,-Map=' + os.path.join(out, 'firmware.map') if a.startswith('-Wl,-Map=') else a for a in args]
    args += ['-fstack-usage', '-fcallgraph-info=su', '-dumpdir', out + os.sep]
    r = subprocess.run(args, cwd=build, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        sys.exit(r.stdout + 'stack_check: link failed')
    return os.path.join(build, elf), new, os.path.dirname(args[0])


def code(tools, elf, out):
    image = os.path.join(out, 'code.bin')
    subprocess.check_call([os.path.join(tools, 'avr-objcopy'), '-O', 'binary', '-j', '.text', '-j', '.data', elf, image])
    with open(image, 'rb') as f:
        return f.read()


def plain(name):
    """Function name without what the optimizer appends (.constprop.0, .part.0, .isra.0)."""
    return name.split('.')[0]


def read_frames(out):
    """[(bytes, function, source line, bounded)] of the .su files"""
    frames = []
    for path in glob.glob(os.path.join(out, '*.su')):
        with open(path) as f:
            for line in f:
                where, size, kind = line.rstrip('\n').split('\t')
                source, func = where.rsplit(':', 1)
                source = source.split('/Firmware/')[-1].rsplit(':', 1)[0]
                frames.append((int(size), func, source, kind != 'dynamic'))
    return sorted(frames, reverse=True)


def read_graph(out):
    """Function names, frame sizes and calls of the .ci files, by linker name"""
    names, sizes, calls = {}, {}, {}
    for path in glob.glob(os.path.join(out, '*.ci')):
        with open(path) as f:
            text = f.read()
        for title, label in re.findall(r'node: \{ title: "([^"]*)" label: "([^"]*)"', text):
            size = re.search(r'\\n(\d+) bytes', label)
            if size:                                  # a node without a size is defined in another file, which gives it
                names[title] = label.split('\\n')[0]
                sizes[title] = int(size.group(1))
        for caller, callee in re.findall(r'edge: \{ sourcename: "([^"]*)" targetname: "([^"]*)"', text):
            calls.setdefault(caller, set()).add(callee)
    return names, sizes, calls


def deepest(title, graph, done, active):
    """(bytes, [(function, frame)], cut) of the deepest path that starts in title. cut: the functions of active
    where a recursion was cut; a result is only kept in done when it does not depend on them."""
    names, sizes, calls = graph
    if title in done:
        return done[title]
    if title not in sizes:
        return 0, [], frozenset()
    if title in active:
        return 0, [], frozenset([title])
    active.add(title)
    best, cut = (0, []), set()
    for callee in sorted(calls.get(title, ())):
        if (plain(names[title]), plain(names.get(callee, callee))) not in CUT:
            size, path, c = deepest(callee, graph, done, active)
            cut |= c
            best = max(best, (size, path), key=lambda p: p[0])
    active.discard(title)
    cut.discard(title)
    result = sizes[title] + best[0], [(names[title], sizes[title])] + best[1], frozenset(cut)
    if not cut:
        done[title] = result
    return result


def main():
    sys.setrecursionlimit(10000)
    build = os.path.abspath(sys.argv[1])
    target = sys.argv[2] if len(sys.argv) > 2 else 'MK3S_lang_base'
    with tempfile.TemporaryDirectory() as out:
        elf, new, tools = link_with_stack_info(build, target, out)
        same = code(tools, elf, out) == code(tools, new, out)
        frames, graph = read_frames(out), read_graph(out)
        symbols = subprocess.check_output([os.path.join(tools, 'avr-nm'), new], text=True)
    static_end = int(re.search(r'^(\w+) \w _end$', symbols, re.M).group(1), 16) & 0xffff
    room = 0x2200 - static_end

    bad = []
    if not same:
        bad.append('the link with stack information gave other code than the build')
    if len(frames) < 100 or 'main' not in graph[1]:
        bad.append('the compiler gave no usable stack information')
    for size, func, source, bounded in frames:
        limit = ALLOWED.get(plain(func), FRAME_MAX)
        if size > limit:
            bad.append('%s (%s) takes %d B of stack, the limit is %d B' % (func, source, size, limit))
        if not bounded and plain(func) not in UNBOUNDED:
            bad.append('%s (%s) has a stack frame without a fixed upper size' % (func, source))

    print('### Stack use of %s, from the call graph\n' % target)
    print('%d B of RAM are left for the stack.\n' % room)
    print('| Largest frames | Bytes | Limit | Source |\n| --- | ---: | ---: | --- |')
    for size, func, source, bounded in frames[:12]:
        print('| `%s` | %d%s | %d | %s |' % (func, size, '' if bounded else ' or more', ALLOWED.get(plain(func), FRAME_MAX), source))
    print('\n| Deepest path (upper bound) | Bytes | Functions (own bytes) |\n| --- | ---: | --- |')
    done = {}
    paths = [deepest(t, graph, done, set())[:2] for t in graph[1] if re.fullmatch(r'main|__vector_\w+', t)]
    for size, path in sorted(paths, key=lambda p: (p[1][0][0] != 'main', -p[0])):
        print('| `%s` | %d | %s |' % (path[0][0], size, ' > '.join('%s (%d)' % p for p in path[1:]) or '-'))
    print()
    for b in bad:
        print('FAILED: %s\n' % b)
        print('::error::stack_check: ' + b, file=sys.stderr)
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
