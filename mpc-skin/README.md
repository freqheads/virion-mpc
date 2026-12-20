# MPC skin development

Editable skin support lives here.

## Source layout

Skin generators and preview code live in `mpc-skin/scripts/`; fonts and source
artwork belong under this directory as well. General build, test and comparison
commands live in the repository's `scripts/` directory. SDK-required project
inputs and generated `skins/` / `Plugin Skins/` outputs keep their package layout.

Run skin checks with `python -m unittest discover -s mpc-skin/tests -p "*_test.py" -v`.
