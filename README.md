<p align="center">
  <img src="./assets/icons/scalable/apps/io.github.CrimsonOrg.CrimsonMesh.svg" alt="Crimson Mesh logo" width="128" height="128">
</p>

<h1 align="center">Crimson Mesh</h1>
<p align="center">A 3D model viewer for Linux, with skeletons and animations.<br>
Open <a href="https://www.khronos.org/gltf/">glTF</a>, FBX, OBJ, STL and many other formats, then orbit or fly through the model.</p>

<p align="center">
  <a href="https://gtk.org">
    <img src="https://img.shields.io/badge/Toolkit-GTK4-4a86cf?logo=gtk&logoColor=white" alt="GTK4">
  </a>
  <a href="https://gnome.pages.gitlab.gnome.org/libadwaita/">
    <img src="https://img.shields.io/badge/Style-libadwaita-3584e4?logo=gnome&logoColor=white" alt="libadwaita">
  </a>
  <a href="https://www.assimp.org/">
    <img src="https://img.shields.io/badge/Models-Assimp-dcc456?logoColor=white" alt="Assimp">
  </a>
</p>

<p align="center">
  <a href="https://github.com/Crimson-Org/crimson-mesh/releases/latest"><b>Download Here!</b></a>
</p>

<p align="center">
  <img src="./demo1.png" alt="Crimson Mesh playing an animated sword">
</p>

## Why

A model sent by a friend or found online should open with a double click, without starting a 3D editor.\
Crimson Mesh shows the model with textures, lighting and animation at once.

## About

### How a model is built

Show the wireframe or the skeleton, and models with only a rig show their bones by themselves.

### Animations

Animations play on their own, and the bar at the bottom pauses, scrubs and steps through them.\
The list of animations opens at the one that plays and keeps your last search, so a file with hundreds of animations is easy to look through.

### Light and backdrop

Turn the shading off to see the plain colours of a model, or pick a lighting setup and a background that suit it.

### What is in the file

The info panel shows the size of the model, its triangles and vertices, and every animation, mesh, material, texture and bone in the file, each in a section that opens and closes.\
Bones show as a tree, and a click on an animation plays it.\
You can select the text, or copy everything on show with one button.

## Building

You need a [C compiler](https://gcc.gnu.org/), [pkg-config](https://www.freedesktop.org/wiki/Software/pkg-config/) and the development files for [GTK4](https://gtk.org), [libadwaita](https://gnome.pages.gitlab.gnome.org/libadwaita/), [Assimp](https://www.assimp.org/) and [libepoxy](https://github.com/anholt/libepoxy).\
On [openSUSE](https://www.opensuse.org/) these come from `sudo zypper install gcc pkg-config gtk4-devel libadwaita-devel assimp-devel libepoxy-devel`.

Steps:
 1. Clone using `git clone --recurse-submodules https://github.com/Crimson-Org/crimson-mesh`
 2. Run `sh .crimson-build/install.sh`

`sh .crimson-build/uninstall.sh` uninstalls Crimson Mesh.
