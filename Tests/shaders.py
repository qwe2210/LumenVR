"""Regenerate the embedded GL source and Vulkan SPIR-V with glslc."""
from pathlib import Path
import subprocess as sp, tempfile, struct, os
base=Path(__file__).resolve().parent
result=["// Generated with Tests/shaders.py from Board.vert and Board.frag.","#pragma once"]
for stage in ("vert","frag"):
    code=(base/("Board."+stage)).read_text()
    with tempfile.TemporaryDirectory() as tmp:
        f=Path(tmp)/"shader.spv"
        sp.run([os.environ.get("GLSLC","glslc"),"-O","-DAPI_VK=1","-fshader-stage="+stage,"-","-o",str(f)],
               input=("#version 450\n"+code).encode(),check=True)
        words=[f"0x{x[0]:08x}" for x in struct.iter_unpack("<I",f.read_bytes())]
    result += ["#ifdef LUMEN_TEST_VULKAN","static const uint32_t "+stage+"[]={"]
    result += [",".join(words[k:k+8])+"," for k in range(0,len(words),8)]
    result += ["};","#else",'static const char* '+stage+'=R"GLSL(#version 150 core',code,')GLSL";',"#endif"]
(base/"Board.h").write_text("\n".join(result)+"\n")
