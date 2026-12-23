# Checks that no filter of a reduced G'MIC update file can reach a command that only the removed
# parts defined, for gmic_stdlib_commercial.sh (COMMERCIAL builds) and CMakeLists.txt (GPL builds).
# Usage: awk -f gmic_stdlib_reach.awk <full library> <reduced update file>
# A command defined in <full library> but not in <reduced update file> would fail, and its code is
# under a licence that the build leaves out. From each filter's command and preview command, the
# commands it calls are followed: the words of its definition, also inside double-quoted strings
# (command lines passed to e.g. 'ac' or 'foreach'), without a leading '+' or '-', that are defined
# commands, alone or followed by a selection ('negative[0]') or a shortcut ('blur.', 'blur..').
# Variables ($name), assignments (name=..., name.=..., a,b:=...), math functions (name(...)), math
# expressions (x,y, x+1) and the rest of the line after messages and checks (e "...", error "...",
# check "...", ...) are not taken for calls. Prints each filter command that reaches one, with the chain of calls, and fails.
function defname(s,   n) {
  if (!match(s, /^\+?[A-Za-z_][A-Za-z0-9_]*[ \t]*:/) || substr(s, RLENGTH + 1, 1) == "=") return ""
  n = s; sub(/[ \t]*:.*$/, "", n); sub(/^\+/, "", n); return n
}
FNR == 1 { file++ }
file == 1 { n = defname($0); if (n != "") full[n] = 1; next }
/^#@gui/ {
  cur = ""
  if (!match($0, /^#@gui(_[a-z]+)?[ \t]*:/) && match($0, /^#@gui(_[a-z]+)?[ \t]+[^:]*:/)) {
    r = substr($0, RLENGTH + 1); gsub(/[ \t]/, "", r); split(r, c, ",")
    for (i = 1; i <= 2; i++) { sub(/[^A-Za-z0-9_].*$/, "", c[i]); if (c[i] != "" && c[i] != "_none_") root[c[i]] = 1 }
  }
  next
}
/^#/ { if (/^#@/) cur = ""; next }
{ n = defname($0); if (n != "") { cur = n; kept[n] = 1; $0 = substr($0, index($0, ":") + 1) }
  if (cur != "") body[cur] = body[cur] "\n" $0 }
END {
  for (n in full) if (!(n in kept)) only[n] = 1
  # the calls of each kept command; via[n]: the callee through which n reaches a command only
  # defined in left-out files (or that command itself, when n calls it)
  for (n in kept) {
    b = body[n]
    # messages and checks are not command lines
    gsub(/(^|[ \t\n;])(e|echo|error|warn|check|skip|u|status|nm|name|v|verbose|_text)(\[[^]]*\])?[ \t]+"[^\n]*/, " ", b)
    m = split(b, w, /[ \t\n;"]+/)
    for (j = 1; j <= m; j++) {
      t = w[j]; sub(/^[-+]+/, "", t)
      # a call is a name alone, with a selection (negative[0]) or a shortcut (blur., blur..)
      if (!match(t, /^[A-Za-z_][A-Za-z0-9_]*/)) continue
      r = substr(t, RLENGTH + 1)
      if (r != "" && r !~ /^\[/ && r !~ /^\.+$/) continue
      t = substr(t, 1, RLENGTH)
      if (t == "" || t == n) continue
      if (t in only) { if (!(n in via)) via[n] = t }
      else if (t in kept) calls[n] = calls[n] " " t
    }
  }
  do {
    changed = 0
    for (n in calls) if (!(n in via)) {
      m = split(calls[n], c, " ")
      for (j = 1; j <= m; j++) if (c[j] in via) { via[n] = c[j]; changed = 1; break }
    }
  } while (changed)
  for (r in root) {
    if (!(r in kept)) { if (r in only) { print "filter command " r " is only in left-out files" > "/dev/stderr"; bad = 1 }; continue }
    if (!(r in via)) continue
    chain = r; n = r; k = 0
    while ((n in via) && k++ < 100) { n = via[n]; chain = chain " -> " n }
    print "the filter command " r " reaches a command only in left-out files: " chain > "/dev/stderr"; bad = 1
  }
  if (bad) exit 1
}
