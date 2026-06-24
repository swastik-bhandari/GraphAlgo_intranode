Overleaf upload instructions
============================
1. On Overleaf: New Project -> Upload Project -> select this zip.
2. Set the main document to intra_node_mpi.tex (Menu -> Main document).
3. Compiler: pdfLaTeX. Compile.

Contents
  intra_node_mpi.tex   main source (article class, two-column)
  figures/             vector PDF figures referenced by the source
  intra_node_mpi.pdf   reference render (Overleaf regenerates its own)

All four figures are generated from the raw benchmark data; regenerate with
scripts/make_paper_figures.py in the project repo.
