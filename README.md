# console_utility_ar

A small clone of the Unix `ar` archiver written in C.

This is a first-year university assignment (Applied Mathematics and Computer
Science, Far Eastern Federal University, 2019). The task was to implement the
core `ar` commands — create, list, print, delete, extract — by reading and
writing the archive format by hand. In 2026 the code was cleaned up: the
original version crashed on macOS and had several memory-safety bugs (see
[History](#history)), and a Makefile and tests were added.

## Build

Requires a C99 compiler and `make` (tested on macOS with Apple clang and on
Linux with GCC).

```sh
make          # builds ./myar
make test     # runs tests/run.sh
make clean
```

## Usage

```
myar r ARCHIVE FILE...   create ARCHIVE from FILE... (overwrites ARCHIVE)
myar t ARCHIVE           list members
myar p ARCHIVE           print the contents of all members
myar d ARCHIVE MEMBER    delete MEMBER from ARCHIVE
myar x ARCHIVE           extract all members into the current directory
```

Example session:

```console
$ printf 'hello\nworld\n' > a.txt
$ printf 'second file\n' > b.txt

$ ./myar r demo.a a.txt b.txt
$ ./myar t demo.a
a.txt
b.txt

$ ./myar p demo.a
hello
world
second file

$ ./myar d demo.a a.txt
$ ./myar t demo.a
b.txt

$ mkdir out && (cd out && ../myar x ../demo.a) && ls out
b.txt

$ ./myar d demo.a nope.txt
myar: nope.txt: no such member
```

Errors go to stderr; the exit status is `0` on success, `1` on errors and `2`
on wrong usage.

## Archive format

`myar` writes the common System V / GNU `ar` format, so archives it creates
can be read by GNU `ar` on Linux and by the BSD `ar` shipped with macOS (both
checked in the tests), and it can read archives created by GNU `ar`.

```
"!<arch>\n"                         8-byte global header
for each member:
  60-byte ASCII header, space-padded fields
    offset  0  16 bytes  name, terminated by '/'
    offset 16  12 bytes  modification time (decimal Unix seconds)
    offset 28   6 bytes  owner uid (decimal)
    offset 34   6 bytes  group gid (decimal)
    offset 40   8 bytes  file mode (octal)
    offset 48  10 bytes  data size in bytes (decimal)
    offset 58   2 bytes  "`\n"
  data, followed by one '\n' if the size is odd
```

The header of the first member from the example above:

```
!<arch>
a.txt/          1796898644  501   0     644     12        `
```

Limitations (kept deliberately small, as in the assignment):

- member names are limited to 15 characters; directory components are dropped
  (`dir/file.txt` is stored as `file.txt`);
- `r` always creates a new archive instead of updating an existing one;
- no symbol table and no long-name extensions (GNU `//` table, BSD `#1/N`),
  so archives produced by macOS `ar` (which always uses `#1/N` names) are
  rejected with an error; GNU symbol tables are skipped by `t`, `p` and `x`.

## Project structure

```
main.c         the whole program
Makefile       build / test / clean
tests/run.sh   end-to-end tests (create, list, print, extract, delete, errors,
               interoperability with the system ar)
```

## History

The 2019 version parsed the archive line by line and had these bugs, fixed in
the cleanup:

- one-byte stack buffer overflow when writing the header terminator
  (`sprintf` of "`\n" at offset 58 of a 60-byte buffer); on macOS this aborted
  the program, so `r` produced an empty archive;
- member metadata (mtime, uid, gid, mode) was taken from the archive file
  instead of each input file;
- out-of-bounds read on empty input files, crashes on missing arguments or
  files (no `argc`/`fopen` checks);
- binary files and members containing header-like lines were handled
  incorrectly; odd-sized members were not padded as the format requires;
- leaked buffers in `x`, incorrect `realloc` sizes.
