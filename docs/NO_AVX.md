# Xenia No-AVX

Este documento registra a primeira etapa de engenharia para um build Windows x64 que não habilita AVX ou AVX2 no compilador. A configuração é ativada com `-DXENIA_NO_AVX=ON` e é coberta pelo workflow `.github/workflows/Windows_No_AVX.yml`.

## Diagnóstico da revisão

| Componente | Situação original | Alteração desta etapa | Resultado atual |
|---|---|---|---|
| Flags de compilação | MSVC usava `/arch:AVX`; GCC/Clang usava `-mavx` | Omitir essas flags e adicionar `-mno-avx -mno-avx2` no alvo x86-64 | Configuração de compilação definida |
| Cópia de memória | `memory.h/.cc` continha `__m256`, `_mm256_*` e caminho AVX2 | Fallback `memcpy`/escalar e seleção conservadora no modo No-AVX | Cobertura estática implementada |
| Detecção inicial | O processo abortava se `Xbyak::util::Cpu::tAVX` fosse falso | O ponto de entrada No-AVX não executa essa barreira global; o backend ainda bloqueia com segurança antes do JIT não adaptado | Não declarar compatibilidade ainda |
| Recompilador PowerPC/JIT | Emite instruções VEX/AVX em vários caminhos x64 e exige AVX no backend/emissor | Nenhuma substituição ampla foi inventada nesta etapa | Bloqueador funcional conhecido |
| Bibliotecas externas | Xbyak e módulos compilados precisam ser verificados | Workflow inspeciona imagens PE com `llvm-objdump` | Validação depende do CI Windows |
| Binários | Não havia verificação automática No-AVX | `tools/check_no_avx.py` falha ao encontrar mnemônicos AVX/VEX/EVEX ou registradores YMM/ZMM/mask | Verificação estática automatizada |
| GitHub Actions | Workflow Windows reutilizável era orientado ao build normal | Novo workflow com `push`, `pull_request`, `workflow_dispatch`, cache, testes, relatório, SHA-256 e ZIP | Preparado para execução no GitHub |

## Uso no GitHub Actions

Abra **Actions → Windows x64 No-AVX → Run workflow**. O artefato esperado é `Xenia-No-AVX-Windows-x64.zip`, acompanhado de SHA-256, metadados e relatório de inspeção.

O workflow falha deliberadamente se não conseguir localizar o disassembler, se o executável não for produzido, se os testes falharem ou se encontrar instruções incompatíveis nos executáveis e DLLs. O relatório de inspeção e `NO_AVX_BUILD.txt` são incluídos no ZIP, evitando publicar um build rotulado como No-AVX quando apenas as flags do compilador foram alteradas.

## O que ainda precisa ser feito

A inspeção do código x64 encontrou muitos usos de métodos `v*` do Xbyak e caminhos condicionais AVX2/AVX-512 em `src/xenia/cpu/backend/x64`. Esses métodos geram código do guest em tempo de execução, portanto uma busca de texto e uma inspeção do PE não provam segurança do JIT. Para concluir a compatibilidade real, é necessário:

1. substituir ou desabilitar todos os emissores VEX/AVX para os caminhos que podem ser alcançados no modo No-AVX;
2. implementar alternativas SSE2/SSSE3 ou escalares preservando a semântica PowerPC/Xenon;
3. testar geração e execução de código recompilado em hardware Windows sem AVX;
4. inspecionar todas as DLLs distribuídas e registrar os resultados do workflow;
5. validar inicialização gráfica e execução de um título legalmente disponibilizado.

O Celeron N5100 do usuário não está disponível neste ambiente. Até uma execução real nesse notebook, este projeto não declara compatibilidade total, inicialização do emulador, inicialização do recompilador ou execução de jogos.
