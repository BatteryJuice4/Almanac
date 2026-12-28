Shaded pictures of the case. Rebuild: in `~/.cache/almanac-render` (`npm install three`), copy these files, run
`~/.venvs/cad/bin/python hardware/case/case.py --glb ~/.cache/almanac-render/models`, copy
`tests/ui/ref/ls044_launcher.png` there as `screen.png`, serve it (`python3 -m http.server 8766`) and run
`node shoot.cjs '[["front","view=front",700,1000]]'` (views in `view.js`).
