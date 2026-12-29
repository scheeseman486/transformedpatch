// Build-time tool, run under Wine: OUT.h then NAME FILE.hlsl KIND ... -> C header with ps_3_0 bytecode, or vs_3_0 for a name that ends in Vertex.
#include <windows.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <string.h>
int main(int n, char** v) {
    FILE* out = fopen(v[1], "wb");
    for (int a = 2; a + 2 < n; a += 3) {
        static char s[65536]; FILE* f = fopen(v[a + 1], "rb"); size_t len = fread(s, 1, sizeof s, f); fclose(f);
        D3D_SHADER_MACRO m[] = {{"KIND", v[a + 2]}, {0, 0}};
        ID3DBlob *b = 0, *e = 0;
        if (FAILED(D3DCompile(s, len, v[a + 1], m, 0, "main", strlen(v[a]) > 6 && !strcmp(v[a] + strlen(v[a]) - 6, "Vertex") ? "vs_3_0" : "ps_3_0", 0, 0, &b, &e))) { fprintf(stderr, "%s\n", e ? (char*)e->GetBufferPointer() : "failed"); return 1; }
        DWORD* d = (DWORD*)b->GetBufferPointer();
        fprintf(out, "static const DWORD %s[] = {", v[a]);
        for (size_t i = 0; i < b->GetBufferSize() / 4; i++) fprintf(out, "%s0x%08lx,", i % 8 ? "" : "\n", d[i]);
        fprintf(out, "\n};\n");
    }
    fclose(out); return 0;
}
