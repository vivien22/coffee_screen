# What test/run.sh may take from its last run instead of building it again (its folder made/), and what it must build.
#   awk -v mode=plan ...   before the builds: objects.todo, tests.todo (the jobs; first= names the tests to start with), obsolete (the files of made/ to remove), kept (what stays good)
#   awk -v mode=keep ...   after them: state.new, deps.new (for the next run), unhashed (the files of deps.new that are not in hashes)
# An object or a test program is taken again only if ALL of this is as when it was built, else it is built:
#   - the contents (sha256) of every file its compilation read, those of the compiler included (the list is the compiler's, -MD);
#   - its options and its sources; the compiler; run.sh and this file;
#   - the file itself in made/ (size, date), and for a program every object it is made of;
#   - no header has appeared nor gone anywhere (it could be found before another one, or answer a __has_include), nor a source of the same name appeared.
# A run that is interrupted leaves no state: the next one builds everything (ccache makes it short).
# It is kept in last/: state (fields split by tabs: I toolchain | N file of the tree | M file of made/, size and date |
# O object or E program, name, recipe, dependencies as numbers of lines of deps), deps (the files read), hashes (of these files).

function base(path) { sub(/.*\//, "", path); return path }

# the file of made/ that is this program or object: a program has .exe on Windows
function file_of(name) { name = base(name); return (name in made) ? name : (name ".exe" in made) ? name ".exe" : "" }

function no_header(path) { return path ~ /\.(md|py|js|sh|awk|csv|txt|html|svg|png|gif|json|pyc)$/ }

function same_file(name,   f) { f = file_of(name); return f != "" && made[f] == made_before[f] }

# every file read is the one that was read then (the numbers in the state are those of the lines of deps)
function same_deps(list,   n, i, d) {
  n = split(list, d, " ")
  for (i = 1; i <= n; i++) if (!(d[i] in good)) return 0
  return n > 0
}

# every object of a program is still good, and is not built again
function same_objects(program,   r, n, i, o) {
  split(recipe[program], r, "|")
  n = split(r[3], o, " ")
  for (i = 1; i <= n; i++) if (!(o[i] in fine)) return 0
  return n > 0
}

# the files read by a compilation, from the .d the compiler wrote, as numbers. "" if there is none: it will be built again
function read_deps(file,   line, all, n, i, w, list) {
  all = ""
  while ((getline line < file) > 0) { sub(/\r$/, "", line); sub(/\\$/, "", line); all = all " " line }
  close(file)
  sub(/^ *[^ ]*: /, "", all)
  gsub(/\\ /, "\001", all)
  gsub(/\\/, "/", all)
  n = split(all, w, " ")
  list = ""
  for (i = 1; i <= n; i++) { gsub(/\001/, " ", w[i]); list = list " " number(w[i]) }
  return list
}
function number(path) {
  if (!(path in number_of)) { number_of[path] = ++paths; path_of[paths] = path }
  return number_of[path]
}

BEGIN { FS = "\t" }
{ sub(/\r$/, "") }

# ---- what is read, in this order (which= before each file)
which == "deps" { path_of[++paths] = $0; number_of[$0] = paths; next }
which == "state" {
  if ($1 == "I") toolchain_before = $2
  else if ($1 == "N") tree_before[$2] = 1
  else if ($1 == "M") made_before[$2] = $3
  else { kind[$2] = $1; recipe[$2] = $3; deps[$2] = $4; order[++entries] = $2 }
  next
}
which ~ /^hashes/ {   # (sha256sum: "hash  path", "hash *path")
  p = $0; sub(/^[^ ]* [ *]/, "", p); h = substr($0, 1, index($0, " ") - 1)
  if (which == "hashes") hash[p] = h; else hash_before[p] = h
  next
}
which == "made" { made[$1] = $2; next }
which == "tree" { if ($1 == "I") toolchain = $2; else { tree[++files] = $2; in_tree[$2] = 1 }; next }
which == "tests" { tests[++count] = $0; next }
which == "objects" { built[++builds] = "O\t" $4 "\t" $1 "|" $2 "|" $3; next }
which == "programs" { if ($5 == "build") built[++builds] = "E\tmade/" $1 "\t" $2 "|" $3 "|" $4; next }

END { if (mode == "plan") plan(); else keep() }

function plan(   i, n, p, all_good, f, t, s, objects, todo, ready, done, linked, linked_with, jobs, again, appeared, wanted) {
  all_good = toolchain != "" && toolchain == toolchain_before
  for (i = 1; i <= files; i++) if (!(tree[i] in tree_before)) {
    if (tree[i] ~ /\.cpp$/) appeared[base(tree[i])] = 1
    else if (!no_header(tree[i])) all_good = 0
  }
  for (p in tree_before) if (!(p in in_tree) && p !~ /\.cpp$/ && !no_header(p)) all_good = 0
  if (all_good) for (i = 1; i <= paths; i++) {
    p = path_of[i]
    if ((p in hash) && hash[p] == hash_before[p] && !(base(p) in appeared)) good[i] = 1
  }
  if (!(number_of["test/run.sh"] in good) || !(number_of["test/reuse.awk"] in good)) for (i in good) delete good[i]
  # what is still good, whether this run needs it or not (a run of one test does not lose the others): the objects, then the programs
  for (i = 1; i <= entries; i++) if (kind[order[i]] == "O" && same_deps(deps[order[i]]) && same_file(order[i])) fine[order[i]] = 1
  for (i = 1; i <= entries; i++) if (kind[order[i]] == "E" && same_deps(deps[order[i]]) && same_file(order[i]) && same_objects(order[i])) fine[order[i]] = 1
  # the jobs. A source is built ONCE for a flavour and a set of options, and shared by every test that has both: they are in the name of the object
  objects = todo = linked = 0
  for (t = 1; t <= count; t++) {
    split(tests[t], f, "\t")   # name, flavour, options, key of both, sources
    n = split(f[5], s, " ")
    linked_with = ""
    ready = 1
    for (i = 1; i <= n; i++) {
      p = s[i]
      sub(/\.cpp$/, "", p); gsub(/\//, "_", p)
      p = "made/" p "." f[4] ".o"
      linked_with = linked_with (i > 1 ? " " : "") p
      if ((p in done) && done[p] != s[i]) { print "FAIL: two sources for the object " p ": " done[p] ", " s[i]; exit 1 }
      if (!(p in done)) {
        done[p] = s[i]; objects++
        if (!(p in fine) || recipe[p] != f[2] "|" f[3] "|" s[i]) {
          delete fine[p]; todo++; again[p] = 1
          print f[2] "\t" f[3] "\t" s[i] "\t" p >"objects.todo"
        }
      }
      if (p in again) ready = 0
    }
    p = "made/" f[1]
    if (!(p in fine) || recipe[p] != f[2] "|" f[3] "|" linked_with) ready = 0
    if (ready) linked++; else delete fine[p]
    jobs[t] = f[1] "\t" f[2] "\t" f[3] "\t" linked_with "\t" (ready ? "ready" : "build")
    if (index(" " first " ", " " f[1] " ") || f[3] ~ / -O2/) { print jobs[t] >"tests.todo"; delete jobs[t] }
  }
  # the longest ones first (above): one that starts last would be alone at the end
  for (t = 1; t <= count; t++) if (t in jobs) print jobs[t] >"tests.todo"
  for (i = 1; i <= entries; i++) if ((order[i] in fine) && (kind[order[i]] == "O" || same_objects(order[i]))) {
    print kind[order[i]] "\t" order[i] "\t" recipe[order[i]] "\t" deps[order[i]] >"kept"
    wanted[file_of(order[i])] = 1
  }
  for (p in made) if (!(p in wanted)) print "made/" p >"obsolete"
  if (toolchain_before != "") print "taken from the last run: " objects - todo " of " objects " objects, " linked " of " count " programs (every test is run)"
}

# (the deps of this run are read again, then numbered anew: only those still used are kept)
function keep(   i, j, n, d, f, list) {
  for (i = 1; i <= paths; i++) old_path[i] = path_of[i]
  for (i in path_of) delete path_of[i]
  for (i in number_of) delete number_of[i]
  paths = 0
  number("test/run.sh"); number("test/reuse.awk")
  print "I\t" toolchain >"state.new"
  for (i = 1; i <= files; i++) print "N\t" tree[i] >"state.new"
  for (i in made) print "M\t" i "\t" made[i] >"state.new"
  for (i = 1; i <= entries; i++) {
    n = split(deps[order[i]], d, " ")
    list = ""
    for (j = 1; j <= n; j++) list = list " " number(old_path[d[j]])
    print kind[order[i]] "\t" order[i] "\t" recipe[order[i]] "\t" list >"state.new"
  }
  for (i = 1; i <= builds; i++) {
    split(built[i], f, "\t")
    if (file_of(f[2]) == "") continue   # (it did not build)
    list = read_deps("d/" base(f[2]) ".d")
    if (list != "") print built[i] "\t" list >"state.new"
  }
  for (i = 1; i <= paths; i++) {
    print path_of[i] >"deps.new"
    if (!(path_of[i] in hash)) print path_of[i] >"unhashed"
  }
}
