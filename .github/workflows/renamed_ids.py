#!/usr/bin/env python3
"""Writes gmic_renamed_ids.txt: the plug-in identifiers of earlier G'MIC versions that are gone.

A filter's plug-in identifier comes from its name ("eu.gmic." and the letters and digits of the
name, Helpers/gmic_parser.cpp), and a host saves it in projects. When G'MIC renames a filter, the
identifier changes, and a project saved with the old one no longer finds its plug-in. The plug-in
registers each old identifier of gmic_renamed_ids.txt as a hidden plug-in, the same filter as the
new identifier (gmic_ofx.cpp, registerGmicPlugins).

This script finds the renames without a list made by hand: it reads the filters of the current
G'MIC release and of each earlier one with the plug-in's own parser (filter_ids.cpp, next to this
script, compiled with $CXX, default c++), and pairs each identifier of an earlier release that the
current one doesn't have with a current filter that the earlier release doesn't have, the first of:
- the filter that runs the same G'MIC command, if exactly one filter of each release runs it;
- the filter whose identifier is the same but for letter case;
- the filter of an old identifier of a later release (paired before) that is the same but for
  letter case (G'MIC 2.2 and 2.3 named their filters in lower case but the first letter, e.g.
  "Flip rotate blocs", which G'MIC 2.8.4 named "Flip & Rotate Blocs"); its line also names the
  rule that paired the later one;
- the filter of the same menu group with the same parameters (the names and types of those that a
  project saves), if exactly one filter of each release in that group has them.
Each line says which rule paired it (the last one is the weakest: check those lines), and whether
the parameters changed: they are reported, not required, since a renamed filter whose parameters
changed still loads, with the values of the parameters that kept their name. Each earlier
identifier that has no pair (a filter that G'MIC removed) is printed on stderr.

The filters of a release are those of its tarball (gmic_<version>.tar.gz): src/gmic_stdlib_community.h
(G'MIC 3 and later: the standard library and the community filters, which the plug-in embeds), or
src/gmic_stdlib.gmic (G'MIC 2). They are read with today's parser, which hides some filters that
an older plug-in showed (2.8.4's Add Grain, Light Leaks and Stylize, which write into G'MIC's
cache): a renamed filter among those is missed. And openfx-gmic's G'MIC 2 builds (Natron 2.3.8
to 2.5) embedded their own copy of the filters (gmic-community's libcgmic/gmic_stdlib_gmic.h),
which may differ from the tarball's. Those builds gave filters of the same name the same
identifier (today's parser adds a suffix to the second one): G'MIC 2.2 and 2.3 have two
"User-defined" filters (Colors' fx_custom_transform and Film emulation's
fx_emulate_film_userdefined), both eu.gmic.Userdefined then; here the first one is, and
eu.gmic.Userdefined2, which never existed, is unpaired.

The earlier releases are only the G'MIC releases of official Natron releases, NATRON_RELEASES
(openfx-gmic's Natron-* tags): those that only openfx-gmic's weekly and testing builds had, such
as G'MIC 4.0.7 to 4.1.0, are not compared, and the script refuses them. Natron 2.3.7 and earlier
had no G'MIC plug-ins.

Each tarball must have the SHA-256 that gmic_sources.txt (GMICSRC_SHA256_<version>) or the
current output file gives its version; get them where CMakeLists.txt does (the GitHub release of
GreycLab/gmic, gmic.eu, or the MacPorts distfiles mirror; G'MIC 2's are on the MacPorts mirror).

Run on each G'MIC bump (gmic_sources.txt), with the new release first, then the releases of
NATRON_RELEASES (add the replaced release there first if an official Natron release shipped it),
and commit the regenerated file.

usage: renamed_ids.py <output file> <current tarball> <earlier tarball>...
"""
import argparse
import collections
import hashlib
import os
import re
import subprocess
import sys
import tarfile
import tempfile
import zlib

_HERE = os.path.dirname(os.path.abspath(__file__))
_HELPERS = os.path.join(_HERE, '..', '..', 'Helpers')

Filter = collections.namedtuple('Filter', 'id group command preview params')

# The G'MIC releases of official Natron releases, the only earlier releases compared: version: the
# Natron releases that shipped it (openfx-gmic's Natron-* tags)
NATRON_RELEASES = {
    '2.2.1': 'Natron 2.3.8 to 2.3.10',
    '2.2.2': 'Natron 2.3.11',
    '2.2.3': 'Natron 2.3.12',
    '2.3.1': 'Natron 2.3.13',
    '2.3.3': 'Natron 2.3.14',
    '2.8.4': 'Natron 2.3.15 to 2.5.0',
}

# the rule of renames() that pairs an old identifier through a later release's old identifier
# (followed by that one's rule, in parentheses)
_AS_LATER_OLD = 'same identifier but for case as a later old identifier'


def header_text(header):
    """Returns the command file that a G'MIC header (gmic_stdlib_community.h) embeds.

    Args:
        header: the text of the header: a byte array, a CImg-serialized, zlib-compressed image of
            the command file followed by a null byte (gmic_stdlib_header.py writes one).

    Returns:
        The bytes of the command file.
    """
    body = header[header.index('{') + 1:header.rindex('}')]
    data = bytes(int(v) for v in re.findall(r'\d+', body))
    # "1 uint8 little_endian\n" then "1 <size> 1 1 #<compressed size>\n" then the zlib stream
    first = data.index(b'\n')
    second = data.index(b'\n', first + 1)
    return zlib.decompress(data[second + 1:]).rstrip(b'\0')


def release_filters(tarball, version, lister, work):
    """Returns the filters of a G'MIC tarball, as today's plug-in reads them.

    Args:
        tarball: the path of gmic_<version>.tar.gz.
        version: its version (from its name).
        lister: the filter_ids executable.
        work: a temporary directory.

    Returns:
        The list of the release's filters (Filter), in file order.
    """
    with tarfile.open(tarball) as tar:
        names = tar.getnames()
        community = 'gmic-%s/src/gmic_stdlib_community.h' % version
        if community in names:
            text = header_text(tar.extractfile(community).read().decode('latin-1'))
        else:
            text = tar.extractfile('gmic-%s/src/gmic_stdlib.gmic' % version).read()
    path = os.path.join(work, 'filters-%s.gmic' % version)
    with open(path, 'wb') as f:
        f.write(text)
    out = subprocess.run([lister, path], check=True, stdout=subprocess.PIPE).stdout.decode('utf-8', 'replace')
    filters = []
    for line in out.splitlines():
        fields = line.split('\t')
        filters.append(Filter(*fields))
    return filters


def command_of(f):
    """Returns the G'MIC command that identifies a filter (its preview command if it has no other)."""
    return f.preview if f.command in ('', '_none_') else f.command


def renames(current, earlier, known):
    """Returns the renames from an earlier release to the current one.

    Args:
        current: the filters of the current release.
        earlier: the filters of an earlier release.
        known: the renames found in the later releases, a dict: old identifier: (new identifier,
            rule).

    Returns:
        A pair: the list of (old identifier, new identifier, rule, same parameters), the rule being
        the text that describes the one that paired them, and the list of the earlier identifiers
        that have no pair.

    Raises:
        ValueError: two old identifiers of known differ only by case, and have different new ones.
    """
    current_ids = {f.id for f in current}
    by_id = {f.id: f for f in current}
    known_lower = {}  # an old identifier in lower case: (new identifier, rule)
    for old, (new, rule) in known.items():
        first = known_lower.setdefault(old.lower(), (new, rule))
        if first[0] != new:
            raise ValueError('%s and another old identifier differ only by case, but are renamed to %s and %s'
                             % (old, new, first[0]))
    earlier_ids = {f.id for f in earlier}
    # the candidates: the current filters that the earlier release doesn't have
    added = [f for f in current if f.id not in earlier_ids]
    gone = [f for f in earlier if f.id not in current_ids]

    def unique(key, f, olds, news):
        """The added filter that has f's key, if f is the only one of olds and it the only one of news."""
        k = key(f)
        if not k[-1] or sum(1 for g in olds if key(g) == k) != 1:
            return None
        found = [a for a in news if key(a) == k]
        return found[0] if len(found) == 1 and found[0].id not in earlier_ids else None

    def as_later_old(f):
        """The current filter of a later release's old identifier that is f's but for case."""
        new = by_id.get(known_lower.get(f.id.lower(), (None,))[0])
        return new if new and new.id not in earlier_ids else None

    def base_rule(f):
        """The rule that paired the later old identifier of as_later_old(f) (its own base, if that one's)."""
        rule = known_lower[f.id.lower()][1]
        return rule[len(_AS_LATER_OLD) + 2:-1] if rule.startswith(_AS_LATER_OLD + ' (') else rule

    def by_command(f):
        return (command_of(f),)

    def by_parameters(f):
        return (f.group, f.params)

    rules = (('same command', lambda f: unique(by_command, f, earlier, current)),
             ('same identifier but for case',
              lambda f: next((a for a in added if a.id.lower() == f.id.lower()), None)),
             (_AS_LATER_OLD, as_later_old),
             ('same group and parameters', lambda f: unique(by_parameters, f, gone, added)))
    pairs, removed = [], []
    for f in gone:
        for rule, match in rules:
            new = match(f)
            if new:
                if rule == _AS_LATER_OLD:
                    rule = '%s (%s)' % (rule, base_rule(f))
                pairs.append((f.id, new.id, rule, new.params == f.params))
                break
        else:
            removed.append(f.id)
    return pairs, removed


def sha256(path):
    """Returns the SHA-256 of a file, in hexadecimal."""
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def known_checksums(sources, output):
    """Returns the SHA-256 that the repository gives each G'MIC release's tarball.

    Args:
        sources: the path of gmic_sources.txt (its GMICSRC_SHA256_<version> lines).
        output: the path of the current gmic_renamed_ids.txt, if any (its header's lines).

    Returns:
        A dict, version: SHA-256 (lowercase hexadecimal).
    """
    known = {}
    patterns = (re.compile(r'^GMICSRC_SHA256_(\d+\.\d+\.\d+)\s*=\s*([0-9a-fA-F]{64})\s*$'),
                re.compile(r"^# (?:- )?G'MIC (\d+\.\d+\.\d+) \((?:gmic_[0-9.]+\.tar\.gz, )?SHA-256 ([0-9a-f]{64})\)"))
    for path in (sources, output):
        if not os.path.exists(path):
            continue
        with open(path, encoding='utf-8') as f:
            for line in f:
                for pattern in patterns:
                    m = pattern.match(line)
                    if m:
                        known.setdefault(m.group(1), m.group(2).lower())
    return known


def _version_key(version):
    """Returns the key that sorts G'MIC versions ('2.8.4') numerically."""
    return tuple(int(n) for n in version.split('.'))


def main():
    """Checks the tarballs, compares their filters and writes the output file.

    The first tarball is the current release, the others the earlier ones, taken from the latest
    to the oldest (by version, whatever their order on the command line): an old identifier that
    several earlier releases have is paired by the latest, and the renames of each release help
    pair those of the older ones.
    Fails (argparse's error) on a tarball whose name has no version, on an earlier one that no
    official Natron release shipped (NATRON_RELEASES), when a release of NATRON_RELEASES has no
    tarball, or on a tarball whose SHA-256 the repository doesn't give or gives another
    (known_checksums).
    """
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('output')
    parser.add_argument('current')
    parser.add_argument('earlier', nargs='+')
    args = parser.parse_args()

    def version(path):
        m = re.match(r'gmic_(\d+\.\d+\.\d+)\.tar\.gz$', os.path.basename(path))
        if not m:
            parser.error('%s: expected gmic_<version>.tar.gz' % path)
        return m.group(1)

    natron_releases = ', '.join(sorted(NATRON_RELEASES, key=_version_key))
    for path in args.earlier:
        if version(path) not in NATRON_RELEASES:
            parser.error('%s: no official Natron release shipped G\'MIC %s (NATRON_RELEASES: %s)' % (
                path, version(path), natron_releases))
    missing = set(NATRON_RELEASES) - {version(path) for path in args.earlier}
    if missing:
        parser.error('no tarball of G\'MIC %s, which official Natron releases shipped '
                     '(NATRON_RELEASES: %s)' % (', '.join(sorted(missing, key=_version_key)),
                                                natron_releases))
    known = known_checksums(os.path.join(_HERE, '..', '..', 'gmic_sources.txt'), args.output)
    checksums = {}
    for path in [args.current] + args.earlier:
        v, h = version(path), sha256(path)
        if known.get(v) != h:
            parser.error('%s: SHA-256 %s, expected %s (gmic_sources.txt or %s)' % (
                path, h, known.get(v, 'one that the repository gives'), args.output))
        checksums[path] = h
    earlier = sorted(args.earlier, key=lambda p: _version_key(version(p)), reverse=True)

    with tempfile.TemporaryDirectory() as work:
        lister = os.path.join(work, 'filter_ids')
        sources = [os.path.join(_HERE, 'filter_ids.cpp')] + [
            os.path.join(_HELPERS, n) for n in ('gmic_parser.cpp', 'gmic_string.cpp', 'gmic_log.cpp')]
        subprocess.run(os.environ.get('CXX', 'c++').split() + ['-std=c++17', '-O1', '-I' + _HELPERS]
                       + sources + ['-o', lister], check=True)
        current_version = version(args.current)
        current = release_filters(args.current, current_version, lister, work)
        aliases = {}  # old identifier: (new identifier, rule, same parameters)
        for path in earlier:
            v = version(path)
            pairs, removed = renames(current, release_filters(path, v, lister, work),
                                     {old: a[:2] for old, a in aliases.items()})
            for old, new, rule, same in pairs:
                aliases.setdefault(old, (new, rule, same))
            if removed:
                print('G\'MIC %s: %d identifiers with no filter in %s: %s' % (
                    v, len(removed), current_version, ' '.join(sorted(removed))), file=sys.stderr)

    lines = [
        '# The plug-in identifiers of earlier G\'MIC releases that the current release renamed:',
        '# "<old identifier> <new identifier>" lines. The plug-in registers each old identifier as',
        '# a hidden plug-in, the same filter as the new one, so that projects saved with it still',
        '# load (gmic_ofx.cpp). The comment says which rule paired them (renamed_ids.py: "same group',
        '# and parameters" is the weakest), and "parameters changed" if the old filter had others.',
        '# Generated by .github/workflows/renamed_ids.py (the bump steps in gmic_sources.txt): do not edit.',
        '# G\'MIC %s (gmic_%s.tar.gz, SHA-256 %s), compared with:' % (
            current_version, current_version, checksums[args.current]),
    ]
    for path in earlier:
        lines.append('# - G\'MIC %s (SHA-256 %s)' % (version(path), checksums[path]))
    for old in sorted(aliases):
        new, rule, same = aliases[old]
        lines.append('%s %s  # %s%s' % (old, new, rule, '' if same else ', parameters changed'))
    with open(args.output, 'w', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    print('%s: %d renamed identifiers' % (args.output, len(aliases)), file=sys.stderr)


if __name__ == '__main__':
    main()
