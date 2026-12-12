#include "../SnippetVaultDialog.hpp"
#include "cliptiq/locale.hpp"
#include <gtk/gtk.h>

namespace cliptiq::native {
std::optional<VaultPassword> ask_vault_password(bool setup) {
    if (!gtk_init_check(nullptr, nullptr)) return {};
    auto dialog = gtk_dialog_new_with_buttons(lc("Snippet encryption"), nullptr, GTK_DIALOG_MODAL,
        lc("Cancel"), GTK_RESPONSE_CANCEL, lc(setup ? "Encrypt snippets" : "Unlock snippets"),
        GTK_RESPONSE_OK, nullptr);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_OK);
    auto box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    gtk_container_set_border_width(GTK_CONTAINER(box), 12);
    gtk_box_set_spacing(GTK_BOX(box), 8);
    auto entry = [&](const char* label) {
        auto field = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(field), lc(label));
        gtk_entry_set_visibility(GTK_ENTRY(field), FALSE);
        gtk_entry_set_max_length(GTK_ENTRY(field), 1024);
        gtk_entry_set_activates_default(GTK_ENTRY(field), TRUE);
        gtk_box_pack_start(GTK_BOX(box), field, FALSE, FALSE, 0);
        return GTK_ENTRY(field);
    };
    auto password = entry(setup ? "Create a master password" : "Enter the master password");
    auto confirm = setup ? entry("Confirm master password") : nullptr;
    if (setup) {
        auto advice = gtk_label_new(lc("We recommend a long, unique passphrase."));
        gtk_label_set_line_wrap(GTK_LABEL(advice), TRUE);
        gtk_label_set_xalign(GTK_LABEL(advice), 0);
        gtk_box_pack_start(GTK_BOX(box), advice, FALSE, FALSE, 0);
    }
    auto show = gtk_check_button_new_with_label(lc("Show password"));
    GtkEntry* fields[] = {password, confirm};
    g_signal_connect(show, "toggled", G_CALLBACK(+[](GtkToggleButton* toggle, gpointer data) {
        auto fields = static_cast<GtkEntry**>(data);
        const bool visible = gtk_toggle_button_get_active(toggle);
        gtk_entry_set_visibility(fields[0], visible);
        if (fields[1]) gtk_entry_set_visibility(fields[1], visible);
    }), fields);
    gtk_box_pack_start(GTK_BOX(box), show, FALSE, FALSE, 0);
    auto remember = gtk_check_button_new_with_label(lc("Remember on this computer"));
    gtk_box_pack_start(GTK_BOX(box), remember, FALSE, FALSE, 0);
    gtk_widget_show_all(box);
    std::optional<VaultPassword> result;
    while (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_OK) {
        std::string_view value(gtk_entry_get_text(password));
        const bool matches = !setup || value == gtk_entry_get_text(confirm);
        if (!value.empty() && matches) {
            result = VaultPassword{std::string(value), bool(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(remember)))};
            break;
        }
        show_vault_error(tr(!value.empty() && !matches ? "The master passwords do not match."
                                                       : "Enter the master password"));
    }
    gtk_entry_set_text(password, "");
    if (confirm) gtk_entry_set_text(confirm, "");
    gtk_widget_destroy(dialog);
    return result;
}

void show_vault_error(const std::string& error) {
    auto dialog = gtk_message_dialog_new(nullptr, GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING,
                                         GTK_BUTTONS_CLOSE, "%s", error.c_str());
    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
}
}
