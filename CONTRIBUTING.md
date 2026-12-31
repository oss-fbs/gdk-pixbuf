Contributing to GdkPixbuf
=========================

Thank you for considering contributing to GdkPixbuf!

**NOTE**: This tree is a C library fork of gdk-pixbuf 2.44.8. It
provides the same practical functionality as the current gdk-pixbuf.
No Rust is required. Image formats are the in-tree C loader modules.

These guidelines are meant for new contributors, regardless of their level
of proficiency. A clear report is easier to review.

GdkPixbuf is a free software utility library, and it would not exist without
contributions from the free and open source software community. There are
many things that we value:

 - bug reporting and fixing
 - documentation and examples
 - tests
 - testing and support for other platforms
 - new features

Send questions to
[oss@familybusinesssoftware.com](mailto:oss@familybusinesssoftware.com).

GdkPixbuf is a library with a long history, and it has been incrementally
modified over years, so it may retain some older coding practices alongside
newer ones.

As it deals with loading image data into user processes, it's also important
to note that GdkPixbuf must always deal with potential security issues.

## How to report bugs

### Security issues

Send security reports to
[oss@familybusinesssoftware.com](mailto:oss@familybusinesssoftware.com).

### Bug reports

If you’re reporting a bug make sure to list:

 1. which version of GdkPixbuf (and its dependencies) are you using?
 2. which operating system are you using?
 3. the necessary steps to reproduce the issue
 4. the expected outcome
 5. a description of the behavior
 6. a small, self-contained example exhibiting the behavior

If the issue includes a crash, you should also include:

 1. the eventual warnings printed on the terminal
 2. a backtrace, obtained with tools such as GDB or LLDB

If the issue includes a memory leak, you should also include:

 - a log of definite leaks from a tool such as [valgrind’s memcheck](http://valgrind.org/docs/manual/mc-manual.html)

For small issues, such as:

 - spelling/grammar fixes in the documentation,
 - typo correction,
 - comment clean ups,
 - changes to metadata files (CI, `.gitignore`),
 - build system changes, or
 - source tree clean ups and reorganizations;

or for self-contained bug fixes where you have implemented and tested a solution
already, send the change directly.

## Your first contribution

### Requirements

If you wish to contribute to GdkPixbuf you will need to install the
appropriate development tools for your operating system, including:

 - make
 - pkg-config
 - a C99 compatible compiler
 - GLib, libpng, libjpeg, libtiff, and libwebp development files

AVIF and SVG also need `libavif` and a C `librsvg-2.0` visible to
`pkg-config` from `deps/prefix`. No Rust is required.

### Getting started

Build this tree:

```sh
$ make
$ make test
```

Once you built GdkPixbuf, you should create a new branch in order
to work on your bug fix, or your feature, undisturbed:

```sh
$ git checkout -b my-amazing-feature
[ work work work ... ]
```

You should run the test suite locally, to verify you are not introducing a
regression; if you are fixing a bug, you should also add a test case to
verify that the fix works and to avoid future regressions; if you are
introducing a new feature, you should write a comprehensive test suite:

```sh
$ make test
```

When introducing a new feature or new API, document it in the header
comments next to the declaration. User-visible notes belong in
`docs/index.html`, which is static HTML. Open that file in a browser.
The man pages in `docs/` are read with `man -l`.

### Commit messages

The expected format for git commit messages is as follows:

```plain
Short explanation of the commit

Longer explanation explaining exactly what’s changed, whether any
external or private interfaces changed, what bugs were fixed (with bug
tracker reference if applicable) and so forth. Be concise but not too
brief.

Closes #1234
```

 - Always add a brief description of the commit to the _first_ line of
 the commit and terminate by two newlines (it will work without the
 second newline, but that is not nice for the interfaces).

 - First line (the brief description) must only be one sentence and
 should start with a capital letter unless it starts with a lowercase
 symbol or identifier. Don’t use a trailing period either. Don’t exceed
 72 characters.

 - The main description (the body) is normal prose and should use normal
 punctuation and capital letters where appropriate. Consider the commit
 message as an email sent to the developers (or yourself, six months
 down the line) detailing **why** you changed something. There’s no need
 to specify the **how**: the changes can be inlined.

 - When committing code on behalf of others use the `--author` option, e.g.
 `git commit -a --author "Joe Coder <joe@coder.org>"` and `--signoff`.

 - If your commit fixes a reported problem, name that report in the
 message body.

### Submitting your contribution for review

Send the patch, or the branch, to
[oss@familybusinesssoftware.com](mailto:oss@familybusinesssoftware.com).

## Project layout

```
├── build-aux
├── docs
├── gdk-pixbuf
│   └── pixops
├── m4
├── po
├── tests
│   └── test-images
│       ├── fail
│       ├── randomly-modified
│       └── reftests
│           └── tga
└── thumbnailer
```

 - `build-aux`: Ancillary files, necessary to build GdkPixbuf
 - `docs`: The GdkPixbuf API reference
 - `gdk-pixbuf`: The core GdkPixbuf source
  - `pixops`: Platform-specific code for pixel operations
 - `po`: Localization files
 - `tests`: Test suite
  - `test-images`: Reference images for the test suite
 - `thumbnailer`: Helper binary for generating thumbnails with GdkPixbuf

### Architecture

GdkPixbuf is divided into logical sections. The declarations are in the
headers under `gdk-pixbuf/`. `docs/index.html` describes the library, and
`docs/scaling.html` describes scaling and compositing.

 - Core: the `GdkPixbuf` object and its properties
 - Construction: creating a `GdkPixbuf` from a buffer
 - I/O: loading and saving image data
 - Image transformations: scaling and compositing
 - `GdkPixbufLoader`, for incremental loading
 - The loadable module interface, for an out-of-tree loader
 - The animation API, for formats that support animation
