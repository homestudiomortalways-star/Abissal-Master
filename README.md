# Abissal Master

VST3 de masterização para metal extremo, inspirado no método que Jens Bogren descreve em entrevistas.
Não é um produto oficial nem tem ligação com ele, e não emula o equipamento dele.

## Compilar no GitHub (Windows)
1. Crie um repositório novo e envie o conteúdo desta pasta (CMakeLists.txt na raiz).
2. Confira se `.github/workflows/build.yml` foi junto. Se o navegador ignorar a pasta, use
   **Add file > Create new file**, digite esse caminho como nome e cole o conteúdo.
3. Aba **Actions** > espere terminar > baixe **AbissalMaster-Windows-VST3**.
4. Copie `Abissal Master.vst3` para `C:\Program Files\Common Files\VST3` e faça o re-scan no Reaper.

## Usar no Reaper
- Coloque por último no master, com o fader do master em 0 dB.
- Tire qualquer limiter que esteja antes dele no master.
- Toque o trecho mais pesado por uns 5 segundos e clique em **Calibrar entrada**. Sem isso, uma mix
  baixa não chega a acionar o compressor, o clipper nem os controles dinâmicos.
- Escolha um preset, toque o trecho mais pesado e ajuste **Volume** olhando Clipper e Limiter.
  Ponto de partida sugerido: até uns 3 dB no clipper e 1 dB no limiter. Se a caixa perder ataque, volte.
- **Volume igualado** compara sem o ganho de volume enganar o ouvido. **Desligue antes de renderizar.**
- **Teto**: -1 dB para streaming; -0,2 dB para CD.
- Os medidores de LUFS integrado e true peak zeram com um clique no painel.

## Cadeia
Limpeza (corte grave, 300 Hz, grave e aspereza dinâmicos) > EQ de tom > compressor de cola >
largura e grave mono > saturação > clipper > limiter > proteção de true peak.
