#!/usr/bin/env python3
"""Build an isolated JIT reference with optional public program readback."""
from pathlib import Path
import subprocess,shlex,json,hashlib
root=Path.cwd();out=root/'private/osc-filter-parity-20261219';source=(root/'comparison/reference/render.cpp').read_text()
method='''    void saveProgram(const char* path) {
        std::vector<uint8_t> state;
        if(!device_->getState(state,synthLib::StateTypeCurrentProgram))throw std::runtime_error("Readback unavailable");
        std::ofstream file(path,std::ios::binary);file.write(reinterpret_cast<const char*>(state.data()),std::streamsize(state.size()));
        if(!file)throw std::runtime_error("Cannot save readback");
    }
'''
source=source.replace('    void process(size_t frames) {',method+'    void process(size_t frames) {')
source=source.replace('mode=="render"&&argc==9','mode=="render"&&(argc==9||argc==10)')
source=source.replace('                const auto count=std::min(block,frames-position);','                if(argc==10 && position==49152)reference.saveProgram(argv[9]);\n                const auto count=std::min(block,frames-position);',1)
path=out/'reference.cpp';path.write_text(source)
commands=subprocess.check_output([str(root/'build/comparison-venv/bin/ninja'),'-C',str(root/'build/reference'),'-t','commands','ti2-reference'],text=True).splitlines();args=shlex.split(next(c for c in commands if ' -c ' in c and 'render.cpp' in c));obj=out/'reference.o';args[args.index('-c')+1]=str(path);args[args.index('-o')+1]=str(obj)
link=shlex.split(commands[-1].split('&&')[1]);link[link.index('CMakeFiles/ti2-reference.dir/render.cpp.o')]=str(obj);link[link.index('-o')+1]=str(out/'reference')
for cmd in (args,link):subprocess.run(cmd,cwd=root/'build/reference',check=True)
(out/'build.json').write_text(json.dumps(dict(source_sha256=hashlib.sha256(path.read_bytes()).hexdigest(),binary_sha256=hashlib.sha256((out/'reference').read_bytes()).hexdigest(),commands=[args,link],scope='same JIT reference with optional public current-program readback; no DSP/firmware modifications'),indent=2)+'\n')
