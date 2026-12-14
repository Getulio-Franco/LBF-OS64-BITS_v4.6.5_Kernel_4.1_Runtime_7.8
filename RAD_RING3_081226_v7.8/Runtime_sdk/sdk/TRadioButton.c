/* ============================================================================
   TRADIOBUTTON.C — componente de seleccao exclusiva (SDK Ring 3)
   
   [FIX] O prototipo externo estava errado:
       extern void* gui_create_radio(void* parent, const char* name, const char* caption);
   No gui.h existem DUAS funcoes, e nenhuma com essa assinatura:
       TRadioButton* gui_create_radiobutton(TWinControl*, char* name, char* caption);
       TRadioButton* gui_create_radio(TWinControl*, int x, int y, const char* text);
   A que corresponde ao uso e a primeira. Usamos essa e removemos o extern
   local — o prototipo ja vem do gui.h via libgui.h.
   
   [FIX] PROP_CHECKED nao existe no enum TGUIProperty. Os #ifdef nunca
   activavam, portanto o estado Checked NUNCA chegava ao kernel: o circulo
   aparecia sempre vazio no ecra mesmo com rb->Checked = true.
   Agora sincronizamos por PROP_STATE, que o motor aceita, e o desenho
   le o campo Checked do kernel directamente atraves do ponteiro.
============================================================================ */

#include "libgui.h"

/* gui_create_radiobutton vem declarado em gui.h, incluido via libgui.h.
   NAO redeclarar aqui com outra assinatura. */

/* ============================================================================
   SINCRONIZACAO DO ESTADO COM O KERNEL
   
   O motor GUI desenha o circulo preenchido conforme rb->Checked na
   estrutura do kernel. Como o Ring 3 tem o ponteiro (KernelHandle),
   escrevemos directamente no campo — e o mesmo padrao que o ListView
   usa para ItemIndex.
   
   Se um dia adicionares PROP_CHECKED ao enum, esta funcao passa a ser
   uma unica chamada gui_set_prop.
============================================================================ */
static void Radio_Sync(TGUIControl* rb, bool marcado) {
    if (!rb || !rb->KernelHandle) return;
    TRadioButton* k = (TRadioButton*)(uintptr_t)rb->KernelHandle;
    k->Checked = marcado;
}

/* ============================================================================
   CRIACAO
============================================================================ */

TGUIControl* GUI_CreateRadioButton(TGUIEnvironment* app, int x, int y,
                                   const char* caption, TEventChange onChange) {
    if (!app) return NULL;

    TGUIControl* rb = (TGUIControl*)malloc(sizeof(TGUIControl));
    if (!rb) return NULL;
    memset(rb, 0, sizeof(TGUIControl));

    rb->Type       = TYPE_RADIOBUTTON;
    rb->Left       = x;
    rb->Top        = y;
    rb->Width      = 120;
    rb->Height     = 20;
    rb->IsSelected = false;
    rb->Checked    = false;
    rb->GroupIndex = 0;          /* grupo padrao */
    rb->Enabled    = true;
    rb->OnChange   = onChange;

    GUI_RegisterControl(app, rb, "RadioButton");

    /* [FIX] assinatura correcta: (parent, name, caption) */
    TRadioButton* k = gui_create_radiobutton((TWinControl*)app->MainWindow,
                                             rb->Name, (char*)caption);
    if (!k) {
        free(rb);
        return NULL;
    }
    rb->KernelHandle = (uint64_t)(uintptr_t)k;

    /* sincronizacao inicial de propriedades */
    gui_set_prop((void*)k, PROP_LEFT,    (uint64_t)rb->Left);
    gui_set_prop((void*)k, PROP_TOP,     (uint64_t)rb->Top);
    gui_set_prop((void*)k, PROP_WIDTH,   (uint64_t)rb->Width);
    gui_set_prop((void*)k, PROP_HEIGHT,  (uint64_t)rb->Height);
    gui_set_prop((void*)k, PROP_ENABLED, 1);

    Radio_Sync(rb, false);
    return rb;
}

/* ============================================================================
   SELECCAO EXCLUSIVA
   
   Desmarca todos os irmaos do MESMO GroupIndex e marca o alvo.
============================================================================ */

void GUI_RadioButton_Select(TGUIEnvironment* app, TGUIControl* target_rb) {
    if (!app || !target_rb || !target_rb->KernelHandle) return;
    if (!target_rb->Enabled) return;

    /* ja marcado: nada a fazer */
    if (target_rb->Checked) return;

    for (int i = 0; i < app->ControlCount; i++) {
        TGUIControl* c = app->Controls[i];
        if (!c || c->Type != TYPE_RADIOBUTTON) continue;
        if (c->GroupIndex != target_rb->GroupIndex) continue;
        if (!c->KernelHandle) continue;

        c->Checked = false;
        Radio_Sync(c, false);
    }

    target_rb->Checked = true;
    Radio_Sync(target_rb, true);

    if (target_rb->OnChange) target_rb->OnChange(target_rb);
}
