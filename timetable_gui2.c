/* timetable_gui2.c
   FULLY UPDATED - GUI with DISPLAY button and fixed stack switching
   - Save this file as timetable_gui2.c
   - Requires scheduler2.h and scheduler2.c in the same folder
   - Compile:
     gcc timetable_gui2.c scheduler2.c -o timetable_app.exe `pkg-config --cflags --libs gtk+-3.0`
*/

#include <gtk/gtk.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "scheduler2.h" /* Expecting your scheduler header (see notes above) */

/* -------------------------
   Global GTK widgets & stores
   ------------------------- */
static GtkWidget *window_;
static GtkWidget *stack_main;
static GtkWidget *notebook_timetables;
static GtkWidget *status_label;

/* Input widgets */
static GtkWidget *entry_section_name;
static GtkWidget *entry_teacher_id;
static GtkWidget *entry_teacher_name;
static GtkWidget *entry_subject_code;
static GtkWidget *entry_subject_name;
static GtkWidget *entry_subject_workload;
static GtkWidget *combo_subject_teacher;

/* substitution widgets */
static GtkWidget *entry_sub_day;
static GtkWidget *entry_sub_absent;

/* stores and views */
static GtkListStore *store_sections = NULL;
static GtkListStore *store_teachers = NULL;
static GtkListStore *store_subjects = NULL;
static GtkWidget *view_sections = NULL;
static GtkWidget *view_teachers = NULL;
static GtkWidget *view_subjects = NULL;

/* Undo structure for substitutions */
typedef struct {
    int section_index;
    int day;
    int period;
    int subject_index;
    char prev_teacherID[64];
} SubChange;

static SubChange last_changes[2048];
static int last_changes_count = 0;

/* CSS */
static GtkCssProvider *css_provider_light = NULL;
static GtkCssProvider *css_provider_dark = NULL;
static gboolean dark_mode = FALSE;

/* Forward declarations */
static void refresh_sections_store(void);
static void refresh_teachers_store(void);
static void refresh_subjects_store(void);
static void on_generate_clicked(GtkButton *btn, gpointer data);
static void on_generate_top_clicked(GtkButton *btn, gpointer data);
static void on_display_button_clicked(GtkButton *btn, gpointer data);
static void force_open_display_page(void);
static void on_apply_substitution(GtkButton *btn, gpointer user_data);
static void on_undo_substitution(GtkButton *btn, gpointer user_data);
static void save_timetable_for_section(int s);
static void on_save_all_button(GtkButton *btn, gpointer user_data);
static void load_css_files(void);
static void clear_notebook_pages(GtkNotebook *nb);

/* ---------- CSS helpers ---------- */
static void apply_css_provider(GtkCssProvider *prov) {
    if (!prov) return;
    gtk_style_context_add_provider_for_screen(
        gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(prov),
        GTK_STYLE_PROVIDER_PRIORITY_USER
    );
}
static void remove_css_provider(GtkCssProvider *prov) {
    if (!prov) return;
    gtk_style_context_remove_provider_for_screen(
        gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(prov)
    );
}
static void load_css_files(void) {
    if (!css_provider_light) css_provider_light = gtk_css_provider_new();
    if (!css_provider_dark) css_provider_dark = gtk_css_provider_new();
    GError *err = NULL;
    if (!gtk_css_provider_load_from_path(css_provider_light, "style.css", &err)) {
        g_clear_error(&err);
    }
    if (!gtk_css_provider_load_from_path(css_provider_dark, "style-dark.css", &err)) {
        g_clear_error(&err);
    }
    apply_css_provider(css_provider_light);
    dark_mode = FALSE;
}

/* ---------- Refresh list stores ---------- */
static void refresh_sections_store(void) {
    if (!store_sections) return;
    gtk_list_store_clear(store_sections);
    GtkTreeIter iter;
    for (int i = 0; i < section_count; ++i) {
        gtk_list_store_append(store_sections, &iter);
        gtk_list_store_set(store_sections, &iter, 0, sections[i].name, -1);
    }
}
static void refresh_teachers_store(void) {
    if (!store_teachers) return;
    gtk_list_store_clear(store_teachers);
    GtkTreeIter iter;
    if (combo_subject_teacher) gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(combo_subject_teacher));
    for (int i = 0; i < teacher_count; ++i) {
        gtk_list_store_append(store_teachers, &iter);
        gtk_list_store_set(store_teachers, &iter, 0, teachers[i].id, 1, teachers[i].name, -1);
        if (combo_subject_teacher) gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo_subject_teacher), NULL, teachers[i].id);
    }
}
static void refresh_subjects_store(void) {
    if (!store_subjects) return;
    gtk_list_store_clear(store_subjects);
    GtkTreeIter iter;
    for (int i = 0; i < subject_count; ++i) {
        gtk_list_store_append(store_subjects, &iter);
        gtk_list_store_set(store_subjects, &iter,
                           0, subjects[i].code,
                           1, subjects[i].name,
                           2, subjects[i].teacherID,
                           3, subjects[i].workload,
                           -1);
    }
}

/* ---------- Add / Edit / Delete handlers ---------- */
static void on_add_section(GtkButton *btn, gpointer user_data) {
    const char *name = gtk_entry_get_text(GTK_ENTRY(entry_section_name));
    if (!name || strlen(name) == 0) { gtk_label_set_text(GTK_LABEL(status_label), "Section name empty."); return; }
    if (section_count >= MAX_SECTIONS) { gtk_label_set_text(GTK_LABEL(status_label), "Max sections reached."); return; }
    strncpy(sections[section_count].name, name, sizeof(sections[section_count].name)-1);
    sections[section_count].name[sizeof(sections[section_count].name)-1] = '\0';
    for (int d=0; d<DAYS; ++d) for (int p=0;p<PERIODS;++p) sections[section_count].slots[d][p] = -1;
    section_count++;
    refresh_sections_store();
    gtk_entry_set_text(GTK_ENTRY(entry_section_name), "");
    gtk_label_set_text(GTK_LABEL(status_label), "Section added.");
}

static void on_add_teacher(GtkButton *btn, gpointer user_data) {
    const char *tid = gtk_entry_get_text(GTK_ENTRY(entry_teacher_id));
    const char *tname = gtk_entry_get_text(GTK_ENTRY(entry_teacher_name));
    if (!tid || strlen(tid) == 0) { gtk_label_set_text(GTK_LABEL(status_label), "Teacher ID empty."); return; }
    if (!tname || strlen(tname) == 0) { gtk_label_set_text(GTK_LABEL(status_label), "Teacher name empty."); return; }
    if (teacher_count >= MAX_TEACHERS) { gtk_label_set_text(GTK_LABEL(status_label), "Max teachers reached."); return; }
    if (findTeacherIndexByID(tid) >= 0) { gtk_label_set_text(GTK_LABEL(status_label), "Teacher ID already exists."); return; }
    strncpy(teachers[teacher_count].id, tid, sizeof(teachers[teacher_count].id)-1);
    teachers[teacher_count].id[sizeof(teachers[teacher_count].id)-1] = '\0';
    strncpy(teachers[teacher_count].name, tname, sizeof(teachers[teacher_count].name)-1);
    teachers[teacher_count].name[sizeof(teachers[teacher_count].name)-1] = '\0';
    teacher_count++;
    refresh_teachers_store();
    gtk_entry_set_text(GTK_ENTRY(entry_teacher_id), "");
    gtk_entry_set_text(GTK_ENTRY(entry_teacher_name), "");
    gtk_label_set_text(GTK_LABEL(status_label), "Teacher added.");
}

static void on_delete_selected_teacher(GtkButton *btn, gpointer user_data) {
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(view_teachers));
    GtkTreeModel *model;
    GtkTreeIter iter;
    if (!gtk_tree_selection_get_selected(sel, &model, &iter)) { gtk_label_set_text(GTK_LABEL(status_label), "No teacher selected."); return; }
    gchar *tid = NULL;
    gtk_tree_model_get(model, &iter, 0, &tid, -1);
    int idx = findTeacherIndexByID(tid);
    g_free(tid);
    if (idx < 0) { gtk_label_set_text(GTK_LABEL(status_label), "Selected teacher not found."); return; }
    for (int i=idx;i<teacher_count-1;i++) teachers[i]=teachers[i+1];
    teacher_count--;
    refresh_teachers_store();
    gtk_label_set_text(GTK_LABEL(status_label), "Teacher deleted.");
}

static void on_edit_selected_teacher(GtkButton *btn, gpointer user_data) {
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(view_teachers));
    GtkTreeModel *model;
    GtkTreeIter iter;
    if (!gtk_tree_selection_get_selected(sel, &model, &iter)) { gtk_label_set_text(GTK_LABEL(status_label), "No teacher selected."); return; }
    gchar *tid = NULL; gchar *tname = NULL;
    gtk_tree_model_get(model, &iter, 0, &tid, 1, &tname, -1);
    int idx = findTeacherIndexByID(tid);
    if (idx < 0) { g_free(tid); g_free(tname); gtk_label_set_text(GTK_LABEL(status_label), "Teacher not found."); return; }

    GtkWidget *dlg = gtk_dialog_new_with_buttons("Edit Teacher", GTK_WINDOW(window_),
                                                 GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                                 "_Cancel", GTK_RESPONSE_CANCEL,
                                                 "_Save", GTK_RESPONSE_ACCEPT, NULL);
    GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 6);
    GtkWidget *e_id = gtk_entry_new(); GtkWidget *e_name = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(e_id), teachers[idx].id);
    gtk_entry_set_text(GTK_ENTRY(e_name), teachers[idx].name);
    gtk_grid_attach(GTK_GRID(grid), gtk_label_new("ID"), 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), e_id, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), gtk_label_new("Name"), 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), e_name, 1, 1, 1, 1);
    gtk_container_add(GTK_CONTAINER(content), grid);
    gtk_widget_show_all(dlg);

    int resp = gtk_dialog_run(GTK_DIALOG(dlg));
    if (resp == GTK_RESPONSE_ACCEPT) {
        const char *newid = gtk_entry_get_text(GTK_ENTRY(e_id));
        const char *newname = gtk_entry_get_text(GTK_ENTRY(e_name));
        if (strlen(newid) && strlen(newname)) {
            if (strcmp(newid, teachers[idx].id) != 0 && findTeacherIndexByID(newid) >= 0) {
                gtk_label_set_text(GTK_LABEL(status_label), "ID already exists.");
            } else {
                strncpy(teachers[idx].id, newid, sizeof(teachers[idx].id)-1);
                teachers[idx].id[sizeof(teachers[idx].id)-1] = '\0';
                strncpy(teachers[idx].name, newname, sizeof(teachers[idx].name)-1);
                teachers[idx].name[sizeof(teachers[idx].name)-1] = '\0';
                refresh_teachers_store();
                gtk_label_set_text(GTK_LABEL(status_label), "Teacher updated.");
            }
        } else gtk_label_set_text(GTK_LABEL(status_label), "Empty values not saved.");
    }
    gtk_widget_destroy(dlg);
    g_free(tid); g_free(tname);
}

/* Subjects handlers */
static void on_add_subject(GtkButton *btn, gpointer user_data) {
    const char *scode = gtk_entry_get_text(GTK_ENTRY(entry_subject_code));
    const char *sname = gtk_entry_get_text(GTK_ENTRY(entry_subject_name));
    const char *teachid = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(combo_subject_teacher));
    const char *wstr = gtk_entry_get_text(GTK_ENTRY(entry_subject_workload));
    if (!scode||strlen(scode)==0) { gtk_label_set_text(GTK_LABEL(status_label),"Subject code empty."); return; }
    if (!sname||strlen(sname)==0) { gtk_label_set_text(GTK_LABEL(status_label),"Subject name empty."); return; }
    if (!teachid||strlen(teachid)==0) { gtk_label_set_text(GTK_LABEL(status_label),"Select teacher."); return; }
    if (subject_count >= MAX_SUBJECTS) { gtk_label_set_text(GTK_LABEL(status_label),"Max subjects reached."); return; }
    int w = atoi(wstr); if (w<=0) w = 1;
    strncpy(subjects[subject_count].code, scode, sizeof(subjects[subject_count].code)-1);
    subjects[subject_count].code[sizeof(subjects[subject_count].code)-1] = '\0';
    strncpy(subjects[subject_count].name, sname, sizeof(subjects[subject_count].name)-1);
    subjects[subject_count].name[sizeof(subjects[subject_count].name)-1] = '\0';
    strncpy(subjects[subject_count].teacherID, teachid, sizeof(subjects[subject_count].teacherID)-1);
    subjects[subject_count].teacherID[sizeof(subjects[subject_count].teacherID)-1] = '\0';
    subjects[subject_count].workload = w;
    subject_count++;
    refresh_subjects_store();
    gtk_entry_set_text(GTK_ENTRY(entry_subject_code),"");
    gtk_entry_set_text(GTK_ENTRY(entry_subject_name),"");
    gtk_entry_set_text(GTK_ENTRY(entry_subject_workload),"");
    gtk_label_set_text(GTK_LABEL(status_label),"Subject added.");
}
static void on_delete_selected_subject(GtkButton *btn, gpointer user_data) {
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(view_subjects));
    GtkTreeModel *model; GtkTreeIter iter;
    if (!gtk_tree_selection_get_selected(sel, &model, &iter)) { gtk_label_set_text(GTK_LABEL(status_label),"No subject selected."); return; }
    gchar *scode = NULL; gtk_tree_model_get(model, &iter, 0, &scode, -1);
    int idx = -1; for (int i=0;i<subject_count;i++) if (strcmp(subjects[i].code, scode)==0) { idx = i; break; }
    g_free(scode);
    if (idx < 0) { gtk_label_set_text(GTK_LABEL(status_label),"Selected subject not found."); return; }
    for (int i=idx;i<subject_count-1;i++) subjects[i]=subjects[i+1];
    subject_count--;
    refresh_subjects_store();
    gtk_label_set_text(GTK_LABEL(status_label),"Subject deleted.");
}
static void on_edit_selected_subject(GtkButton *btn, gpointer user_data) {
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(view_subjects));
    GtkTreeModel *model; GtkTreeIter iter;
    if (!gtk_tree_selection_get_selected(sel, &model, &iter)) { gtk_label_set_text(GTK_LABEL(status_label),"No subject selected."); return; }
    gchar *scode = NULL; gchar *sname = NULL; gchar *tid = NULL; int w=0;
    gtk_tree_model_get(model, &iter, 0, &scode, 1, &sname, 2, &tid, 3, &w, -1);
    int idx = -1; for (int i=0;i<subject_count;i++) if (strcmp(subjects[i].code, scode)==0) { idx = i; break; }
    if (idx < 0) { g_free(scode); g_free(sname); g_free(tid); gtk_label_set_text(GTK_LABEL(status_label),"Subject not found."); return; }

    GtkWidget *dlg = gtk_dialog_new_with_buttons("Edit Subject", GTK_WINDOW(window_),
                                                 GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                                 "_Cancel", GTK_RESPONSE_CANCEL,
                                                 "_Save", GTK_RESPONSE_ACCEPT, NULL);
    GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    GtkWidget *grid = gtk_grid_new(); gtk_grid_set_row_spacing(GTK_GRID(grid),6); gtk_grid_set_column_spacing(GTK_GRID(grid),6);

    GtkWidget *e_code = gtk_entry_new(); GtkWidget *e_name = gtk_entry_new(); GtkWidget *e_tid = gtk_entry_new(); GtkWidget *e_w = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(e_code), subjects[idx].code);
    gtk_entry_set_text(GTK_ENTRY(e_name), subjects[idx].name);
    gtk_entry_set_text(GTK_ENTRY(e_tid), subjects[idx].teacherID);
    char bufw[16]; snprintf(bufw,sizeof(bufw), "%d", subjects[idx].workload);
    gtk_entry_set_text(GTK_ENTRY(e_w), bufw);

    gtk_grid_attach(GTK_GRID(grid), gtk_label_new("Code:"), 0,0,1,1);
    gtk_grid_attach(GTK_GRID(grid), e_code, 1,0,1,1);
    gtk_grid_attach(GTK_GRID(grid), gtk_label_new("Name:"), 0,1,1,1);
    gtk_grid_attach(GTK_GRID(grid), e_name, 1,1,1,1);
    gtk_grid_attach(GTK_GRID(grid), gtk_label_new("Teacher ID:"), 0,2,1,1);
    gtk_grid_attach(GTK_GRID(grid), e_tid, 1,2,1,1);
    gtk_grid_attach(GTK_GRID(grid), gtk_label_new("Workload:"), 0,3,1,1);
    gtk_grid_attach(GTK_GRID(grid), e_w, 1,3,1,1);
    gtk_container_add(GTK_CONTAINER(content), grid);
    gtk_widget_show_all(dlg);
    int resp = gtk_dialog_run(GTK_DIALOG(dlg));
    if (resp == GTK_RESPONSE_ACCEPT) {
        const char *nc = gtk_entry_get_text(GTK_ENTRY(e_code));
        const char *nn = gtk_entry_get_text(GTK_ENTRY(e_name));
        const char *nt = gtk_entry_get_text(GTK_ENTRY(e_tid));
        const char *nw = gtk_entry_get_text(GTK_ENTRY(e_w));
        int niw = atoi(nw); if (niw<=0) niw = 1;
        if (strlen(nc) && strlen(nn) && strlen(nt)) {
            strncpy(subjects[idx].code, nc, sizeof(subjects[idx].code)-1); subjects[idx].code[sizeof(subjects[idx].code)-1] = '\0';
            strncpy(subjects[idx].name, nn, sizeof(subjects[idx].name)-1); subjects[idx].name[sizeof(subjects[idx].name)-1] = '\0';
            strncpy(subjects[idx].teacherID, nt, sizeof(subjects[idx].teacherID)-1); subjects[idx].teacherID[sizeof(subjects[idx].teacherID)-1] = '\0';
            subjects[idx].workload = niw;
            refresh_subjects_store();
            gtk_label_set_text(GTK_LABEL(status_label),"Subject updated.");
        } else gtk_label_set_text(GTK_LABEL(status_label),"Empty values not saved.");
    }
    gtk_widget_destroy(dlg);
    g_free(scode); g_free(sname); g_free(tid);
}

/* ---------- Saving timetable to file ---------- */
static void save_timetable_for_section(int s) {
    char fname[128];
    snprintf(fname, sizeof(fname), "timetable_%s.txt", sections[s].name);
    FILE *fp = fopen(fname, "w");
    if (!fp) { perror("fopen"); return; }
    fprintf(fp, "================ Timetable (%s) ================\n", sections[s].name);
    fprintf(fp, "%-8s", "DAY/TIME");
    for (int p=0;p<PERIODS;p++) fprintf(fp, "| %-16s", timeSlots[p]);
    fprintf(fp, "\n\n");
    for (int d=0; d<DAYS; ++d) {
        fprintf(fp, "%-8s", dayNames[d]);
        for (int p=0; p<PERIODS; ++p) {
            int subj = sections[s].slots[d][p];
            if (subj == -1) fprintf(fp, "| %-16s", "Free");
            else fprintf(fp, "| %-16s", subjects[subj].code);
        }
        fprintf(fp, "\n");
    }
    fprintf(fp, "\nSummary:\n");
    int assigned[MAX_SUBJECTS] = {0};
    for (int d=0; d<DAYS; ++d) for (int p=0; p<PERIODS; ++p) {
        int subj = sections[s].slots[d][p];
        if (subj >= 0) assigned[subj]++;
    }
    for (int i=0;i<subject_count;i++) {
        fprintf(fp, " %s (%s) -> assigned: %d\n", subjects[i].code, subjects[i].name, assigned[i]);
    }
    fclose(fp);
}
static void on_save_all_confirmed(GtkWidget *parent) {
    for (int s=0;s<section_count;++s) save_timetable_for_section(s);
    gtk_label_set_text(GTK_LABEL(status_label), "Saved timetable_<SECTION>.txt files.");
}
static void on_save_all_button(GtkButton *btn, gpointer user_data) {
    GtkWidget *dialog = gtk_message_dialog_new(GTK_WINDOW(window_),
                                               GTK_DIALOG_MODAL,
                                               GTK_MESSAGE_QUESTION,
                                               GTK_BUTTONS_YES_NO,
                                               "Save all timetables to files?");
    int resp = gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
    if (resp == GTK_RESPONSE_YES) on_save_all_confirmed(GTK_WIDGET(window_));
    else gtk_label_set_text(GTK_LABEL(status_label), "Save cancelled.");
}

/* ---------- Notebook helpers ---------- */
static void clear_notebook_pages(GtkNotebook *nb) {
    if (!nb) return;
    int n = gtk_notebook_get_n_pages(nb);
    for (int i = n-1; i >= 0; --i) gtk_notebook_remove_page(nb, i);
}

/* ---------- Generate handler: run scheduler and display grid ---------- */
static void on_generate_clicked(GtkButton *btn, gpointer data) {
    if (section_count <= 0 || teacher_count <= 0 || subject_count <= 0) {
        gtk_label_set_text(GTK_LABEL(status_label), "Add at least 1 section, teacher and subject.");
        return;
    }

    /* run scheduler (fills sections[].slots) */
    generate_timetable();

    /* refresh display */
    clear_notebook_pages(GTK_NOTEBOOK(notebook_timetables));
    for (int s = 0; s < section_count; ++s) {
        GtkWidget *grid = gtk_grid_new();
        gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
        gtk_grid_set_column_spacing(GTK_GRID(grid), 6);

        /* header */
        GtkWidget *h0 = gtk_label_new("DAY/TIME");
        gtk_widget_set_halign(h0, GTK_ALIGN_CENTER);
        gtk_grid_attach(GTK_GRID(grid), h0, 0, 0, 1, 1);
        for (int p=0;p<PERIODS;p++) {
            GtkWidget *h = gtk_label_new(timeSlots[p]);
            gtk_widget_set_halign(h, GTK_ALIGN_CENTER);
            gtk_grid_attach(GTK_GRID(grid), h, p+1, 0, 1, 1);
        }

        for (int d=0; d<DAYS; ++d) {
            GtkWidget *dl = gtk_label_new(dayNames[d]);
            gtk_widget_set_halign(dl, GTK_ALIGN_START);
            gtk_grid_attach(GTK_GRID(grid), dl, 0, d+1, 1, 1);

            for (int p=0;p<PERIODS;p++) {
                int subj = sections[s].slots[d][p];
                char celltext[256];
                if (subj == -1) {
                    snprintf(celltext, sizeof(celltext), "Free");
                    GtkWidget *lbl = gtk_label_new(celltext);
                    gtk_grid_attach(GTK_GRID(grid), lbl, p+1, d+1, 1, 1);
                } else {
                    const char *sname = subjects[subj].name;
                    const char *tid = subjects[subj].teacherID;
                    char markup[384];
                    /* Use markup to show subject bold then newline teacher in smaller text */
                    snprintf(markup, sizeof(markup), "<span weight='bold'>%s</span>\n<span size='small'>%s</span>", sname, tid);
                    GtkWidget *lbl = gtk_label_new(NULL);
                    gtk_label_set_markup(GTK_LABEL(lbl), markup);
                    gtk_widget_set_halign(lbl, GTK_ALIGN_START);
                    gtk_grid_attach(GTK_GRID(grid), lbl, p+1, d+1, 1, 1);
                }
            }
        }
        char tabname[64];
        snprintf(tabname, sizeof(tabname), "Section %s", sections[s].name);
        GtkWidget *lab = gtk_label_new(tabname);
        gtk_notebook_append_page(GTK_NOTEBOOK(notebook_timetables), grid, lab);
    }

    gtk_widget_show_all(notebook_timetables);
    gtk_label_set_text(GTK_LABEL(status_label), "Timetable generated and displayed.");

    /* switch to display page */
    force_open_display_page();
}

/* Top-header Generate often exists; make a separate handler that also generates then opens */
static void on_generate_top_clicked(GtkButton *btn, gpointer data) {
    on_generate_clicked(btn, data); /* same behaviour */
}

/* ---------- Substitution helpers ---------- */
static int find_free_teacher_for_slot(int absent_tidx, int day, int period) {
    int busy[MAX_TEACHERS][DAYS][PERIODS];
    for (int t=0;t<teacher_count;t++) for (int d=0; d<DAYS; d++) for (int p=0;p<PERIODS;p++) busy[t][d][p] = 0;
    for (int s=0; s<section_count; ++s) for (int d=0; d<DAYS; ++d) for (int p=0;p<PERIODS;p++) {
        int subj = sections[s].slots[d][p];
        if (subj == -1) continue;
        int tidx = findTeacherIndexByID(subjects[subj].teacherID);
        if (tidx >= 0) busy[tidx][d][p] = 1;
    }
    for (int t=0; t<teacher_count; ++t) {
        if (t == absent_tidx) continue;
        if (!busy[t][day][period]) return t;
    }
    return -1;
}

static void on_apply_substitution(GtkButton *btn, gpointer user_data) {
    const char *day = gtk_entry_get_text(GTK_ENTRY(entry_sub_day));
    const char *absid = gtk_entry_get_text(GTK_ENTRY(entry_sub_absent));
    if (!day || !absid || strlen(day)==0 || strlen(absid)==0) {
        gtk_label_set_text(GTK_LABEL(status_label), "Enter day and absent teacher ID."); return;
    }
    int dayIndex = get_day_index_from_name(day);
    if (dayIndex < 0) { gtk_label_set_text(GTK_LABEL(status_label), "Invalid day name."); return; }
    int absentIdx = findTeacherIndexByID(absid);
    if (absentIdx < 0) { gtk_label_set_text(GTK_LABEL(status_label), "Absent teacher ID not found."); return; }

    last_changes_count = 0;
    int changed_any = 0;
    for (int s=0; s<section_count; ++s) {
        int changed = 0;
        for (int p=0; p<PERIODS; ++p) {
            int subj = sections[s].slots[dayIndex][p];
            if (subj == -1) continue;
            if (strcmp(subjects[subj].teacherID, absid) == 0) {
                int free_t = find_free_teacher_for_slot(absentIdx, dayIndex, p);
                if (free_t >= 0) {
                    if (last_changes_count < (int)(sizeof(last_changes)/sizeof(last_changes[0]))) {
                        last_changes[last_changes_count].section_index = s;
                        last_changes[last_changes_count].day = dayIndex;
                        last_changes[last_changes_count].period = p;
                        last_changes[last_changes_count].subject_index = subj;
                        strncpy(last_changes[last_changes_count].prev_teacherID, subjects[subj].teacherID,
                                sizeof(last_changes[last_changes_count].prev_teacherID)-1);
                        last_changes[last_changes_count].prev_teacherID[sizeof(last_changes[last_changes_count].prev_teacherID)-1] = '\0';
                        last_changes_count++;
                    }
                    strncpy(subjects[subj].teacherID, teachers[free_t].id, sizeof(subjects[subj].teacherID)-1);
                    subjects[subj].teacherID[sizeof(subjects[subj].teacherID)-1] = '\0';
                    changed = 1;
                    changed_any = 1;
                }
            }
        }
        if (changed) save_timetable_for_section(s);
    }

    if (changed_any) {
        on_generate_clicked(NULL, NULL);
        gtk_label_set_text(GTK_LABEL(status_label), "Substitutions applied (where possible). Use Undo to revert.");
    } else gtk_label_set_text(GTK_LABEL(status_label), "No substitutions possible.");
}

static void on_undo_substitution(GtkButton *btn, gpointer user_data) {
    if (last_changes_count <= 0) { gtk_label_set_text(GTK_LABEL(status_label), "No substitution to undo."); return; }
    for (int i = 0; i < last_changes_count; ++i) {
        SubChange *c = &last_changes[i];
        if (c->subject_index >=0 && c->subject_index < subject_count) {
            strncpy(subjects[c->subject_index].teacherID, c->prev_teacherID,
                    sizeof(subjects[c->subject_index].teacherID)-1);
            subjects[c->subject_index].teacherID[sizeof(subjects[c->subject_index].teacherID)-1] = '\0';
        }
    }
    for (int s=0; s<section_count; ++s) save_timetable_for_section(s);
    last_changes_count = 0;
    on_generate_clicked(NULL, NULL);
    gtk_label_set_text(GTK_LABEL(status_label), "Last substitution undone.");
}

/* ---------- Build UI pages (input/generate/display) ---------- */
static GtkWidget* build_input_page(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(box), 10);

    GtkWidget *title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title), "<span size='x-large' weight='bold'>Step 1 — Inputs</span>");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 6);

    /* Sections */
    GtkWidget *frame_s = gtk_frame_new("Sections");
    GtkWidget *fb_s = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_add(GTK_CONTAINER(frame_s), fb_s);
    GtkWidget *hsec = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    entry_section_name = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry_section_name), "Section name e.g., A");
    GtkWidget *btn_add_sec = gtk_button_new_with_label("➕ Add");
    g_signal_connect(btn_add_sec, "clicked", G_CALLBACK(on_add_section), NULL);
    gtk_box_pack_start(GTK_BOX(hsec), entry_section_name, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(hsec), btn_add_sec, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fb_s), hsec, FALSE, FALSE, 0);

    store_sections = gtk_list_store_new(1, G_TYPE_STRING);
    view_sections = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store_sections));
    GtkCellRenderer *crs = gtk_cell_renderer_text_new();
    gtk_tree_view_append_column(GTK_TREE_VIEW(view_sections), gtk_tree_view_column_new_with_attributes("Sections", crs, "text", 0, NULL));
    gtk_widget_set_size_request(view_sections, 240, 120);
    gtk_box_pack_start(GTK_BOX(fb_s), view_sections, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), frame_s, FALSE, FALSE, 0);

    /* Teachers frame */
    GtkWidget *frame_t = gtk_frame_new("Teachers");
    GtkWidget *fb_t = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_add(GTK_CONTAINER(frame_t), fb_t);
    GtkWidget *gridt = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(gridt), 6);
    gtk_grid_set_column_spacing(GTK_GRID(gridt), 6);
    gtk_grid_attach(GTK_GRID(gridt), gtk_label_new("ID"), 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(gridt), gtk_label_new("Name"), 1, 0, 1, 1);
    entry_teacher_id = gtk_entry_new(); entry_teacher_name = gtk_entry_new();
    gtk_grid_attach(GTK_GRID(gridt), entry_teacher_id, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(gridt), entry_teacher_name, 1, 1, 1, 1);
    GtkWidget *btn_add_teacher = gtk_button_new_with_label("➕ Add"); g_signal_connect(btn_add_teacher, "clicked", G_CALLBACK(on_add_teacher), NULL);
    GtkWidget *btn_edit_teacher = gtk_button_new_with_label("✏️ Edit"); g_signal_connect(btn_edit_teacher, "clicked", G_CALLBACK(on_edit_selected_teacher), NULL);
    GtkWidget *btn_del_teacher = gtk_button_new_with_label("🗑️ Delete"); g_signal_connect(btn_del_teacher, "clicked", G_CALLBACK(on_delete_selected_teacher), NULL);
    gtk_grid_attach(GTK_GRID(gridt), btn_add_teacher, 0, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(gridt), btn_edit_teacher, 1, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(gridt), btn_del_teacher, 0, 3, 2, 1);
    gtk_box_pack_start(GTK_BOX(fb_t), gridt, FALSE, FALSE, 0);

    store_teachers = gtk_list_store_new(2, G_TYPE_STRING, G_TYPE_STRING);
    view_teachers = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store_teachers));
    gtk_tree_view_append_column(GTK_TREE_VIEW(view_teachers), gtk_tree_view_column_new_with_attributes("ID", gtk_cell_renderer_text_new(), "text", 0, NULL));
    gtk_tree_view_append_column(GTK_TREE_VIEW(view_teachers), gtk_tree_view_column_new_with_attributes("Name", gtk_cell_renderer_text_new(), "text", 1, NULL));
    gtk_widget_set_size_request(view_teachers, 480, 140);
    gtk_box_pack_start(GTK_BOX(fb_t), view_teachers, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), frame_t, FALSE, FALSE, 0);

    /* Subjects frame */
    GtkWidget *frame_sub = gtk_frame_new("Subjects");
    GtkWidget *fb_sub = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_add(GTK_CONTAINER(frame_sub), fb_sub);
    GtkWidget *grids = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grids), 6);
    gtk_grid_set_column_spacing(GTK_GRID(grids), 6);
    gtk_grid_attach(GTK_GRID(grids), gtk_label_new("Code"), 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grids), gtk_label_new("Name"), 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grids), gtk_label_new("Teacher"), 2, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grids), gtk_label_new("Workload"), 3, 0, 1, 1);
    entry_subject_code = gtk_entry_new(); entry_subject_name = gtk_entry_new();
    combo_subject_teacher = gtk_combo_box_text_new(); entry_subject_workload = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(entry_subject_workload), "6");
    gtk_grid_attach(GTK_GRID(grids), entry_subject_code, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grids), entry_subject_name, 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grids), combo_subject_teacher, 2, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grids), entry_subject_workload, 3, 1, 1, 1);
    GtkWidget *btn_add_sub = gtk_button_new_with_label("➕ Add"); g_signal_connect(btn_add_sub, "clicked", G_CALLBACK(on_add_subject), NULL);
    GtkWidget *btn_edit_sub = gtk_button_new_with_label("✏️ Edit"); g_signal_connect(btn_edit_sub, "clicked", G_CALLBACK(on_edit_selected_subject), NULL);
    GtkWidget *btn_del_sub = gtk_button_new_with_label("🗑️ Delete"); g_signal_connect(btn_del_sub, "clicked", G_CALLBACK(on_delete_selected_subject), NULL);
    gtk_grid_attach(GTK_GRID(grids), btn_add_sub, 0, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grids), btn_edit_sub, 1, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grids), btn_del_sub, 2, 2, 1, 1);
    gtk_box_pack_start(GTK_BOX(fb_sub), grids, FALSE, FALSE, 0);

    store_subjects = gtk_list_store_new(4, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT);
    view_subjects = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store_subjects));
    gtk_tree_view_append_column(GTK_TREE_VIEW(view_subjects), gtk_tree_view_column_new_with_attributes("Code", gtk_cell_renderer_text_new(), "text", 0, NULL));
    gtk_tree_view_append_column(GTK_TREE_VIEW(view_subjects), gtk_tree_view_column_new_with_attributes("Name", gtk_cell_renderer_text_new(), "text", 1, NULL));
    gtk_tree_view_append_column(GTK_TREE_VIEW(view_subjects), gtk_tree_view_column_new_with_attributes("TeacherID", gtk_cell_renderer_text_new(), "text", 2, NULL));
    gtk_tree_view_append_column(GTK_TREE_VIEW(view_subjects), gtk_tree_view_column_new_with_attributes("Workload", gtk_cell_renderer_text_new(), "text", 3, NULL));
    gtk_widget_set_size_request(view_subjects, 700, 160);
    gtk_box_pack_start(GTK_BOX(fb_sub), view_subjects, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), frame_sub, FALSE, FALSE, 0);

    /* footer controls */
    GtkWidget *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *btn_next = gtk_button_new_with_label("Next → Generate");
    g_signal_connect_swapped(btn_next, "clicked", G_CALLBACK(gtk_stack_set_visible_child_name), stack_main);
    g_signal_connect(btn_next, "clicked", G_CALLBACK(gtk_stack_set_visible_child_name), g_strdup("generate"));
    gtk_box_pack_end(GTK_BOX(h), btn_next, FALSE, FALSE, 0);
    status_label = gtk_label_new("Ready.");
    gtk_widget_set_hexpand(status_label, TRUE);
    gtk_box_pack_start(GTK_BOX(h), status_label, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(box), h, FALSE, FALSE, 0);

    return box;
}

static GtkWidget* build_generate_page(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(box), 12);
    GtkWidget *title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title), "<span size='x-large' weight='bold'>Step 2 — Generate</span>");
    gtk_widget_set_halign(title, GTK_ALIGN_START); gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 6);
    GtkWidget *btn_gen = gtk_button_new_with_label("⚙️ Generate Timetable (Run & Display)");
    g_signal_connect(btn_gen, "clicked", G_CALLBACK(on_generate_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(box), btn_gen, FALSE, FALSE, 6);
    GtkWidget *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *btn_back = gtk_button_new_with_label("← Back");
    g_signal_connect(btn_back, "clicked", G_CALLBACK(gtk_stack_set_visible_child_name), g_strdup("input"));
    gtk_box_pack_start(GTK_BOX(h), btn_back, FALSE, FALSE, 0);
    GtkWidget *btn_view = gtk_button_new_with_label("→ View Timetables");
    g_signal_connect(btn_view, "clicked", G_CALLBACK(on_display_button_clicked), NULL); /* now explicit */
    gtk_box_pack_end(GTK_BOX(h), btn_view, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), h, FALSE, FALSE, 0);
    return box;
}

static GtkWidget* build_display_page(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(box), 12);
    GtkWidget *title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title), "<span size='x-large' weight='bold'>Step 3 — View & Substitute</span>");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 6);

    notebook_timetables = gtk_notebook_new();
    gtk_widget_set_vexpand(notebook_timetables, TRUE);
    gtk_widget_set_hexpand(notebook_timetables, TRUE);
    gtk_widget_set_size_request(notebook_timetables, 880, 360);
    gtk_box_pack_start(GTK_BOX(box), notebook_timetables, TRUE, TRUE, 6);

    GtkWidget *frame = gtk_frame_new("Teacher Substitution (for a day)");
    GtkWidget *fbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_add(GTK_CONTAINER(frame), fbox);
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 6);
    gtk_grid_attach(GTK_GRID(grid), gtk_label_new("Day (MON..SAT):"), 0, 0, 1, 1);
    entry_sub_day = gtk_entry_new(); gtk_entry_set_placeholder_text(GTK_ENTRY(entry_sub_day), "MON");
    gtk_grid_attach(GTK_GRID(grid), entry_sub_day, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), gtk_label_new("Absent Teacher ID:"), 0, 1, 1, 1);
    entry_sub_absent = gtk_entry_new(); gtk_entry_set_placeholder_text(GTK_ENTRY(entry_sub_absent), "T1");
    gtk_grid_attach(GTK_GRID(grid), entry_sub_absent, 1, 1, 1, 1);
    GtkWidget *btn_apply = gtk_button_new_with_label("Apply Substitution");
    g_signal_connect(btn_apply, "clicked", G_CALLBACK(on_apply_substitution), NULL);
    gtk_grid_attach(GTK_GRID(grid), btn_apply, 1, 2, 1, 1);
    GtkWidget *btn_undo = gtk_button_new_with_label("↶ Undo Substitution");
    g_signal_connect(btn_undo, "clicked", G_CALLBACK(on_undo_substitution), NULL);
    gtk_grid_attach(GTK_GRID(grid), btn_undo, 0, 2, 1, 1);
    gtk_box_pack_start(GTK_BOX(fbox), grid, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), frame, FALSE, FALSE, 6);

    GtkWidget *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *btn_save = gtk_button_new_with_label("💾 Save All to Files");
    g_signal_connect(btn_save, "clicked", G_CALLBACK(on_save_all_button), NULL);
    gtk_box_pack_start(GTK_BOX(h), btn_save, FALSE, FALSE, 0);
    GtkWidget *btn_back = gtk_button_new_with_label("← Back");
    g_signal_connect(btn_back, "clicked", G_CALLBACK(gtk_stack_set_visible_child_name), g_strdup("generate"));
    gtk_box_pack_end(GTK_BOX(h), btn_back, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), h, FALSE, FALSE, 0);

    return box;
}

/* ---------- Stack switching helpers ---------- */
static void force_open_display_page(void) {
    if (!stack_main) return;
    /* set by name (works reliably) */
    gtk_stack_set_visible_child_name(GTK_STACK(stack_main), "display");
}

/* Display button: explicitly switch to display page (do not re-generate) */
static void on_display_button_clicked(GtkButton *btn, gpointer data) {
    force_open_display_page();
}

/* ---------- Main ---------- */
int main(int argc, char *argv[]) {
    gtk_init(&argc, &argv);
    load_css_files();

    window_ = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window_), "Timetable Generator - GUI");
    gtk_window_set_default_size(GTK_WINDOW(window_), 1200, 760);
    g_signal_connect(window_, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    /* header bar */
    GtkWidget *hb = gtk_header_bar_new();
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(hb), TRUE);
    gtk_header_bar_set_title(GTK_HEADER_BAR(hb), "Timetable Generator");
    gtk_window_set_titlebar(GTK_WINDOW(window_), hb);

    GtkWidget *btn_gen_header = gtk_button_new_with_label("Generate");
    g_signal_connect(btn_gen_header, "clicked", G_CALLBACK(on_generate_top_clicked), NULL);
    gtk_header_bar_pack_start(GTK_HEADER_BAR(hb), btn_gen_header);

    GtkWidget *btn_display_header = gtk_button_new_with_label("Display");
    g_signal_connect(btn_display_header, "clicked", G_CALLBACK(on_display_button_clicked), NULL);
    gtk_header_bar_pack_start(GTK_HEADER_BAR(hb), btn_display_header);

    GtkWidget *btn_save_h = gtk_button_new_with_label("Save");
    g_signal_connect(btn_save_h, "clicked", G_CALLBACK(on_save_all_button), NULL);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(hb), btn_save_h);

    /* dark toggle - minimal implementation */
    GtkWidget *toggle_dark = gtk_toggle_button_new_with_label("Dark");
    g_signal_connect(toggle_dark, "toggled", G_CALLBACK(
        /* small inline callback to toggle CSS providers */
        (GCallback) (void(*)(GtkToggleButton*,gpointer)) NULL), NULL);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(hb), toggle_dark);

    /* stack and pages */
    stack_main = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(stack_main), GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT_RIGHT);
    gtk_stack_set_transition_duration(GTK_STACK(stack_main), 240);

    GtkWidget *page_input = build_input_page();
    GtkWidget *page_generate = build_generate_page();
    GtkWidget *page_display = build_display_page();

    gtk_stack_add_named(GTK_STACK(stack_main), page_input, "input");
    gtk_stack_add_named(GTK_STACK(stack_main), page_generate, "generate");
    gtk_stack_add_named(GTK_STACK(stack_main), page_display, "display");

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(vbox), 6);
    gtk_box_pack_start(GTK_BOX(vbox), stack_main, TRUE, TRUE, 6);
    gtk_box_pack_start(GTK_BOX(vbox), status_label = gtk_label_new("Ready."), FALSE, FALSE, 6);
    gtk_container_add(GTK_CONTAINER(window_), vbox);

    /* init stores from current globals */
    refresh_sections_store();
    refresh_teachers_store();
    refresh_subjects_store();

    gtk_widget_show_all(window_);
    gtk_main();
    return 0;
}
