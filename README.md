# LBF-OS64-BITS_v4.6.5_Kernel_4.1_Runtime_7.8
SISTEMA OPERACIONAL  x86-64 BITS

# LBF-OS64 BITS — Kernel 4.1 | Runtime 7.8 | SDK 7.8

> **Nova evolução do LBF-OS64 BITS**
>
> **Kernel 4.1 | Runtime 7.8 | SDK 7.8**
>
> Esta atualização traz melhorias significativas no processo de inicialização, armazenamento SATA/AHCI, gerenciamento de janelas, Explorer, GUI e ferramentas de diagnóstico.

---

## 🚀 Principais novidades — Kernel 4.1

O Kernel 4.1 representa uma evolução importante na infraestrutura do LBF-OS64 BITS, com otimizações no processo de boot, correções na comunicação entre as camadas de armazenamento, melhorias no ambiente gráfico e novas ferramentas de diagnóstico.

| Componente | Melhorias implementadas |
|---|---|
| ⚙️ Kernel 4.1 | Otimizações de inicialização e infraestrutura |
| 🚀 Boot | Splash gráfico progressivo com 11 fases |
| ⏱️ TSC | Medição individual do tempo de cada fase do boot |
| 💽 AHCI | Otimização da detecção de portas SATA sem dispositivos |
| 🔧 Storage | Correção da interface AHCI para a camada de armazenamento |
| ✍️ SATA | Implementação e registro da escrita SATA |
| 🖥️ Explorer | Menu Iniciar redesenhado e gerenciamento de janelas |
| 🪟 Window Manager | Minimizar, maximizar e restaurar janelas externas |
| 🎨 GUI / WM | Melhorias no TForm, barra de título e controles gráficos |
| 🧠 Heap Manager | Diagnóstico read-only do heap via SYS_HEAP_INFO |
| 🔌 UART Lab | Aviso sobre compartilhamento da COM1 com o log do Kernel |
| 🔴 Runtime 7.8 | Continuidade da integração com o ambiente de aplicações |
| 🧰 SDK 7.8 | Componentes gráficos e interfaces de desenvolvimento |

---

## ⚙️ Kernel 4.1 — Inicialização e desempenho

### Splash gráfico progressivo

O processo de inicialização recebeu uma reformulação com a implementação de um splash gráfico progressivo.

Principais melhorias:

- Inicialização visual dividida em 11 fases.
- Barra de progresso para acompanhar o andamento do boot.
- Indicadores visuais de execução das tarefas.
- Feedback em modo VGA texto antes da inicialização do vídeo.
- Sumário de inicialização organizado por fase.
- Medição individual do tempo de execução utilizando o TSC (Time Stamp Counter).

A instrumentação permite acompanhar o comportamento das diferentes etapas da inicialização e identificar quais componentes consomem mais tempo.

### Otimização da detecção AHCI

Foi implementada uma otimização importante no processo de identificação dos dispositivos SATA.

Quando uma porta AHCI não possui dispositivo conectado, identificado por `SSTS.DET = 0`, o Kernel agora encerra imediatamente a análise daquela porta.

**Resultado observado durante os testes:**

- Tempo anterior de inicialização: aproximadamente 100 segundos.
- Tempo após a otimização: aproximadamente 20 segundos.

Essa melhoria reduz significativamente o tempo de inicialização em configurações com portas SATA sem dispositivos conectados.

---

## 💽 Armazenamento — Correções AHCI e SATA

Uma das áreas que recebeu maior atenção no Kernel 4.1 foi a integração entre o driver AHCI e a camada de armazenamento.

Durante os testes foram identificados problemas na comunicação entre as interfaces, incluindo incompatibilidade de assinaturas de funções e inconsistências na convenção de retorno.

### Adaptador AHCI → Storage

Foi corrigido o adaptador responsável pela comunicação entre o driver AHCI e a camada de armazenamento.

Anteriormente, uma conversão de ponteiro de função com assinatura incompatível provocava deslocamento dos argumentos recebidos pela função.

Esse problema podia resultar em corrupção dos parâmetros utilizados nas operações DMA.

A correção elimina o cast incompatível e estabelece uma chamada com assinatura adequada entre as camadas.

### Escrita SATA

Foi corrigida a integração da operação de escrita SATA.

Anteriormente, o ponteiro `write_fn` permanecia como `NULL`, impedindo que a camada de armazenamento utilizasse corretamente a função de gravação.

Com a correção, a operação de escrita passa a ser registrada e disponibilizada pela interface correspondente.

### Convenção de retorno entre camadas

Foi corrigida a diferença de convenção de retorno entre as interfaces:

- HAL: `0 = sucesso`.
- Storage: `1 = sucesso`.

A conversão agora é realizada corretamente entre as camadas, evitando interpretações incorretas do resultado das operações.

### Command List compartilhada

O layout da Command List passou a ser definido em um único header compartilhado.

Essa alteração evita divergências entre as estruturas utilizadas pelas diferentes camadas do driver.

Também foi implementado um procedimento de read-back para confirmação das informações utilizadas.

### Correção do stride das portas

Foi corrigido o deslocamento utilizado no acesso às estruturas das portas AHCI:

- Valor anterior: `0x3C`.
- Valor corrigido: `0x80`.

A correção estabelece o stride adequado para acessar as estruturas de portas do controlador.

Essas mudanças aumentam a consistência da comunicação entre AHCI, HAL e Storage, especialmente nas operações de leitura, escrita e transferência DMA.

---

## 🖥️ Explorer — Evolução do ambiente gráfico

O Explorer recebeu melhorias importantes na organização visual, no gerenciamento das janelas e na interação com as aplicações externas.

### Menu Iniciar redesenhado

- Menu Iniciar com nova organização visual.
- Submenu dedicado aos jogos.
- Implementação de faixa lateral.
- Melhor organização dos acessos às aplicações e ferramentas.

### Gerenciamento de janelas externas

Foi implementado suporte para minimizar, maximizar e restaurar janelas de aplicações externas.

A funcionalidade utiliza blit escalado com mapeamento inverso das coordenadas dos cliques.

Isso permite que os eventos de mouse sejam convertidos corretamente para as coordenadas originais da aplicação.

**Um diferencial importante:** a aplicação não precisa conhecer ou implementar o processo de redimensionamento realizado pelo Explorer.

O gerenciamento fica concentrado na infraestrutura gráfica do sistema.

### Barra de título

As janelas passaram a contar com três botões de controle:

- Minimizar.
- Maximizar.
- Fechar.

Os botões são desenhados pelo compositor, mantendo a responsabilidade visual e de gerenciamento centralizada no ambiente gráfico.

### Taskbar e controle de foco

Foram implementadas melhorias nos botões das janelas na barra de tarefas:

- Controle correto do foco das aplicações.
- Validação dos slots utilizados pelas janelas.
- Eliminação de botões fantasmas.
- Melhor sincronização entre as janelas abertas e a taskbar.

### Otimização gráfica

Também foram realizadas melhorias internas:

- Fundo pré-renderizado.
- Coleta de slots com intervalos controlados.
- Redraw seletivo.
- Redução de redesenhos desnecessários.

### Reinicialização e desligamento

O Explorer agora disponibiliza operações de:

- Reiniciar o sistema.
- Desligar o sistema.

As operações contam com diálogo de confirmação, evitando acionamentos acidentais.

---

## 🎨 GUI / Window Manager

A infraestrutura gráfica e o gerenciamento de janelas receberam novas funcionalidades e correções.

### TForm — Estado das janelas

O componente `TForm` recebeu suporte a:

- Estado da janela.
- Geometria original para restauração.
- Controle das dimensões anteriores à maximização.
- Integração com as operações de minimizar, maximizar e restaurar.

### Hit-test centralizado

Foi implementada a função:

`gui_form_titlebar_hit`

Essa função centraliza a identificação de interações na barra de título, facilitando o tratamento dos eventos de mouse e a integração com o Window Manager.

### Labels aprimorados

Os Labels agora permitem configurar opcionalmente:

- Cor do texto.
- Cor de fundo.

Isso amplia as possibilidades de construção de interfaces gráficas utilizando os componentes do SDK.

### Correção no gui_create_form

Foi corrigida uma falha na criação de formulários.

A função `gui_create_form` não estava definindo corretamente `Control.Type`.

Com a correção, o tipo do controle passa a ser inicializado adequadamente, evitando inconsistências no reconhecimento e tratamento dos componentes gráficos.

---

## 🧠 Heap Manager — Diagnóstico de memória

O Heap Manager recebeu integração com a syscall:

`SYS_HEAP_INFO`

A ferramenta realiza um varrimento read-only do heap, permitindo consultar informações da memória sem modificar suas estruturas durante o diagnóstico.

Essa abordagem permite investigar o comportamento do gerenciamento de memória e acompanhar informações importantes para análise do Kernel e das aplicações.

---

## 🔌 UART Lab v2.1 — Comunicação serial

O UART Lab recebeu um aviso específico sobre o compartilhamento da porta COM1 com o sistema de registro do Kernel.

Essa informação é importante porque o log do Kernel e a aplicação de comunicação serial podem utilizar a mesma porta física.

O aviso ajuda a identificar possíveis conflitos durante os testes e evita interpretações equivocadas do comportamento da comunicação serial.

---

## 🔴 Runtime 7.8 e SDK 7.8

O Kernel 4.1 mantém a integração com o Runtime 7.8 e o SDK 7.8.

As melhorias no Explorer, Window Manager e GUI ampliam a infraestrutura disponível para as aplicações nativas.

A separação das responsabilidades entre Kernel, infraestrutura gráfica e aplicações permite que os componentes do Runtime aproveitem os recursos do sistema sem precisar implementar individualmente operações que pertencem ao gerenciamento centralizado de janelas.

---

## 🧪 Filosofia de desenvolvimento

O desenvolvimento do LBF-OS64 BITS segue uma abordagem na qual cada aplicação também serve como instrumento para testar e aperfeiçoar o próprio sistema operacional.

O Kernel 4.1 demonstra essa filosofia:

- O splash progressivo permite medir o desempenho do boot.
- O TSC permite investigar o tempo de execução das fases.
- O AHCI permite identificar gargalos na detecção de dispositivos.
- As ferramentas de armazenamento ajudam a validar as operações SATA.
- O Explorer exercita o gerenciamento de janelas.
- O Heap Manager permite investigar a memória.
- O UART Lab auxilia nos testes de comunicação serial.

O objetivo é construir um sistema no qual as ferramentas, aplicações e infraestrutura evoluam de maneira integrada.

**Identificar problemas, compreender suas causas, corrigir a arquitetura e validar os resultados.**

Essa é a proposta de desenvolvimento do LBF-OS64 BITS.

---

## 📦 Identificação da versão

**Projeto:** LBF-OS64 BITS  
**Versão:** 4.6.5  
**Kernel:** 4.1  
**Runtime:** 7.8  
**SDK:** 7.8  
**Arquitetura:** x86-64  
**Linguagens:** C e Assembly  
**Sistema de arquivos:** FAT32

**Repositório oficial:**

https://github.com/Getulio-Franco/LBF-OS64-BITS_v4.6.5_Kernel_3.9_Runtime_7.8

---

**LBF-OS64 BITS — Sistema operacional construído do zero.**

Tecnologia aberta ao conhecimento, construída com transparência e desenvolvida para o futuro.
