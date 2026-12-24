# Ordo API reference

Generated from the public headers; do not edit.

To read it in a browser, run this from the Library's directory and open the address it prints:

```sh
python3 docs/api/serve.py
```

- [ordo.h](ordo.md): Ordo orders graphs and solves choices. Nodes and items are numbers; their meaning stays with the caller.
- [extensions/search/ordo_search.h](ordo_search.md): Ordo::Search fills roles with numbered items and finds the best assemblies under a score the caller computes. No callbacks and no threads.
