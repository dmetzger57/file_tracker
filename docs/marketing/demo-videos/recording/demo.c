// Copyright (c) 2026 Dennis Metzger
// SPDX-License-Identifier: MIT
//
// Renders the demo video from the real app. Built and run by record_demo.sh.
//
// It includes file_tracker_unified.c, opens the app's window, drives its widgets through the story in
// main() and renders each frame off screen (window, camera, pointer, captions) to ffmpeg. The scans are
// real; damage() plants the corrupt, changed and new files, and the first run is backdated 91 days.
// Edit main() to change the story: say() sets the caption, cardin() shows a title card, press() and
// row() click, cam() zooms, linebox() highlights a line of text.
// FAST=1 renders 2 frames a second, for a quick check of the story.

#include <pwd.h>
#include <unistd.h>
#include <string.h>
static struct passwd *demo_pw(uid_t u){static struct passwd p; (void)u; p.pw_name="demo"; return &p;}
static int demo_host(char*b,size_t n){strncpy(b,"demo-mac",n);return 0;}
#define getpwuid demo_pw
#define gethostname demo_host
#define main app_main
#include "file_tracker_unified.c"
#undef main
#include <math.h>
#include <utime.h>
#include <fcntl.h>
#define W 1920
#define H 1080
#define FPS 30
#define CAPH 128
static AppWindow *w; static FILE *ff; static GdkPaintable *pt; static long nf;
static double px=900,py=500; static double ripple=-1;           // pointer, window coordinates
static double cz=1,cx=0,cy=0;                                    // camera: zoom and centre (window coords)
static char cap[300]="",capold[300]=""; static double capa=1;
static double card=0; static char ct[200],cs[400]; static GdkTexture *icon; static gboolean pointer=TRUE;
static double hx,hy,hw,hh,ha,hp=1,hmin=150;                                    // highlight box

static void text(GtkSnapshot*s,const char*t,const char*font,double x,double y,double width,const char*col,double a,PangoAlignment al){
  PangoLayout*l=gtk_widget_create_pango_layout(w->window,NULL); PangoFontDescription*f=pango_font_description_from_string(font);
  pango_layout_set_font_description(l,f); pango_layout_set_markup(l,t,-1); pango_layout_set_width(l,width*PANGO_SCALE); pango_layout_set_alignment(l,al); pango_layout_set_spacing(l,8*PANGO_SCALE);
  GdkRGBA c; gdk_rgba_parse(&c,col); c.alpha*=a; gtk_snapshot_save(s); gtk_snapshot_translate(s,&GRAPHENE_POINT_INIT(x,y)); gtk_snapshot_append_layout(s,l,&c); gtk_snapshot_restore(s);
  pango_font_description_free(f); g_object_unref(l);}
static void rect(GtkSnapshot*s,double x,double y,double ww,double h,const char*col,double a){GdkRGBA c;gdk_rgba_parse(&c,col);c.alpha*=a;gtk_snapshot_append_color(s,&c,&GRAPHENE_RECT_INIT(x,y,ww,h));}
static void disc(GtkSnapshot*s,double x,double y,double r,const char*col,double a){GskRoundedRect q;gsk_rounded_rect_init_from_rect(&q,&GRAPHENE_RECT_INIT(x-r,y-r,2*r,2*r),r);gtk_snapshot_push_rounded_clip(s,&q);rect(s,x-r,y-r,2*r,2*r,col,a);gtk_snapshot_pop(s);}
static void frame(void){
  static int fast=-1; if(fast<0)fast=getenv("FAST")!=NULL;
  if(fast&&nf%15){while(g_main_context_iteration(NULL,FALSE));if(w->current_scanner_scan)g_usleep(10000);nf++;return;}
  gint64 t0=g_get_monotonic_time(); do{ while(g_main_context_iteration(NULL,FALSE)&&g_get_monotonic_time()-t0<60000); g_usleep(1500);}while(g_get_monotonic_time()-t0<24000);
  double ww=gdk_paintable_get_intrinsic_width(pt),wh=gdk_paintable_get_intrinsic_height(pt);
  double fit=MIN((W-90.0)/ww,(H-CAPH-70.0)/wh), k=fit*cz, ah=H-CAPH;
  double fx=cx?cx:ww/2, fy=cy?cy:wh/2; double e=fmin(1,(cz-1)/.25); fx=ww/2+(fx-ww/2)*e; fy=wh/2+(fy-wh/2)*e;
  double ox=W/2-fx*k, oy=ah/2-fy*k;
  if(ww*k>W){ox=CLAMP(ox,W-ww*k-20,20);} if(wh*k>ah){oy=CLAMP(oy,ah-wh*k-20,20);}
  GtkSnapshot*s=gtk_snapshot_new();
  GskColorStop st[2]={{0,{.11,.17,.29,1}},{1,{.04,.06,.11,1}}};
  gtk_snapshot_append_linear_gradient(s,&GRAPHENE_RECT_INIT(0,0,W,H),&GRAPHENE_POINT_INIT(0,0),&GRAPHENE_POINT_INIT(W,H),st,2);
  gtk_snapshot_save(s); gtk_snapshot_translate(s,&GRAPHENE_POINT_INIT(ox,oy)); gtk_snapshot_scale(s,k,k);
  GskRoundedRect r; gsk_rounded_rect_init_from_rect(&r,&GRAPHENE_RECT_INIT(0,0,ww,wh),10);
  GdkRGBA sh={0,0,0,.55}; gtk_snapshot_append_outset_shadow(s,&r,&sh,0,8,1,26);
  gtk_snapshot_push_rounded_clip(s,&r); gdk_paintable_snapshot(pt,s,ww,wh);
  disc(s,21,21,6,"#ff5f57",1);disc(s,41,21,6,"#febc2e",1);disc(s,61,21,6,"#28c840",1);
  gtk_snapshot_pop(s);
  if(ha>0){GskRoundedRect q;gsk_rounded_rect_init_from_rect(&q,&GRAPHENE_RECT_INIT(hx-6,hy-hp,hw+12,hh+2*hp),5);float b[4]={1.6,1.6,1.6,1.6};GdkRGBA c={1,.8,.2,ha};GdkRGBA cc[4]={c,c,c,c};gtk_snapshot_append_border(s,&q,b,cc);}
  if(ripple>=0)disc(s,px,py,6+22*ripple,"#4da3ff",.55*(1-ripple));
  if(pointer){GskPathBuilder*b=gsk_path_builder_new();double P[][2]={{0,0},{0,17},{4,13.2},{6.9,19.6},{9.6,18.4},{6.8,12.2},{12.2,12.2}};gsk_path_builder_move_to(b,px,py);for(int i=1;i<7;i++)gsk_path_builder_line_to(b,px+P[i][0]*1.15,py+P[i][1]*1.15);gsk_path_builder_close(b);GskPath*p=gsk_path_builder_free_to_path(b);GdkRGBA bl={0,0,0,1},wt={1,1,1,1};GskStroke*q=gsk_stroke_new(2.6);gtk_snapshot_append_stroke(s,p,q,&wt);gtk_snapshot_append_fill(s,p,GSK_FILL_RULE_WINDING,&bl);gsk_stroke_free(q);gsk_path_unref(p);}
  gtk_snapshot_restore(s);
  rect(s,0,H-CAPH,W,CAPH,"#0a0f1c",.96); rect(s,0,H-CAPH,W,2,"#3b82f6",.8);
  if(capold[0]&&capa<1)text(s,capold,"Helvetica Neue Medium 27",60,H-CAPH+38,W-120,"#ffffff",1-fmin(1,capa*2),PANGO_ALIGN_CENTER);
  if(cap[0])text(s,cap,"Helvetica Neue Medium 27",60,H-CAPH+38,W-120,"#ffffff",capold[0]?fmax(0,capa*2-1):capa,PANGO_ALIGN_CENTER);
  if(card>0){gtk_snapshot_push_opacity(s,card);gtk_snapshot_append_linear_gradient(s,&GRAPHENE_RECT_INIT(0,0,W,H),&GRAPHENE_POINT_INIT(0,0),&GRAPHENE_POINT_INIT(W,H),st,2);
    if(icon)gtk_snapshot_append_texture(s,icon,&GRAPHENE_RECT_INIT(W/2-100,215,200,200));
    text(s,ct,"Helvetica Neue Bold 54",160,470,W-320,"#ffffff",1,PANGO_ALIGN_CENTER); text(s,cs,"Helvetica Neue 29",260,610,W-520,"#b9c7e0",1,PANGO_ALIGN_CENTER); gtk_snapshot_pop(s);}
  GskRenderNode*n=gtk_snapshot_free_to_node(s); GdkTexture*t=gsk_renderer_render_texture(gtk_native_get_renderer(GTK_NATIVE(w->window)),n,&GRAPHENE_RECT_INIT(0,0,W,H));
  static guchar buf[W*H*4]; gdk_texture_download(t,buf,W*4); fwrite(buf,1,sizeof buf,ff); g_object_unref(t); gsk_render_node_unref(n); nf++;}
static double ez(double t){return t*t*(3-2*t);}
static void hold(double s){for(int i=0;i<s*FPS;i++){if(capa<1)capa=fmin(1,capa+1.0/12);frame();}}
static void say(const char*t){strcpy(capold,cap);g_strlcpy(cap,t,sizeof cap);capa=0;}
static void go(double x,double y,double s){double a=px,b=py;int n=s*FPS;for(int i=1;i<=n;i++){double e=ez((double)i/n);px=a+(x-a)*e;py=b+(y-b)*e;if(capa<1)capa=fmin(1,capa+1.0/12);frame();}}
static void click(void){for(int i=0;i<=8;i++){ripple=i/8.0;frame();}ripple=-1;}
static void cam(double z,double x,double y,double s){double a=cz,b=cx?cx:x,c=cy?cy:y;if(!x){x=b;y=c;}int n=s*FPS;for(int i=1;i<=n;i++){double e=ez((double)i/n);cz=a+(z-a)*e;cx=b+(x-b)*e;cy=c+(y-c)*e;if(capa<1)capa=fmin(1,capa+1.0/12);frame();}if(z==1)cx=cy=0;}
static void at(GtkWidget*v,double fx,double fy,double*x,double*y){graphene_rect_t r;if(!gtk_widget_compute_bounds(v,w->window,&r))g_error("no bounds");*x=r.origin.x+r.size.width*fx;*y=r.origin.y+r.size.height*fy;}
static void press(GtkWidget*v,double s){double x,y;at(v,.5,.55,&x,&y);go(x,y,s);click();}
static GtkWidget*find(GtkWidget*r,const char*t){const char*l=GTK_IS_LABEL(r)?gtk_label_get_text(GTK_LABEL(r)):GTK_IS_BUTTON(r)?gtk_button_get_label(GTK_BUTTON(r)):NULL;if(l&&!strcmp(l,t)&&gtk_widget_get_mapped(r))return r;for(GtkWidget*c=gtk_widget_get_first_child(r);c;c=gtk_widget_get_next_sibling(c)){GtkWidget*f=find(c,t);if(f)return f;}return NULL;}
static GtkWidget*need(GtkWidget*r,const char*t){GtkWidget*f=find(r,t);if(!f)g_error("not found: %s",t);return f;}
static void page(const char*title,const char*id){press(need(w->nav,title),.7);app_window_show_page(w,id);hold(.5);}
static void row(GtkWidget*list,const char*t){GtkWidget*l=need(list,t);press(l,.7);GtkWidget*r=gtk_widget_get_ancestor(l,GTK_TYPE_LIST_BOX_ROW);gtk_list_box_select_row(GTK_LIST_BOX(list),GTK_LIST_BOX_ROW(r));if(list==w->scanner_volumes_list&&!*gtk_editable_get_text(GTK_EDITABLE(w->scanner_path_entry)))g_signal_emit_by_name(list,"row-activated",r);hold(.35);}
static void typebuf(GtkWidget*v,const char*t){GtkTextBuffer*b=gtk_text_view_get_buffer(GTK_TEXT_VIEW(v));gtk_text_buffer_set_text(b,"",-1);for(const char*p=t;*p;p++){gtk_text_buffer_insert_at_cursor(b,p,1);frame();frame();}}
static void box(GtkWidget*v,double fx0,double fy0,double fx1,double fy1){double x,y,X,Y;at(v,fx0,fy0,&x,&y);at(v,fx1,fy1,&X,&Y);hx=x;hy=y;hw=X-x;hh=Y-y;for(int i=1;i<=8;i++){ha=i/8.0;if(capa<1)capa=fmin(1,capa+1.0/12);frame();}}
static void unbox(void){for(int i=7;i>=0;i--){ha=i/8.0;frame();}}
// a line of a text view, by its first characters
static gboolean linebox(GtkWidget*v,const char*t,int nlines){GtkTextBuffer*b=gtk_text_view_get_buffer(GTK_TEXT_VIEW(v));GtkTextIter a,s,e;gtk_text_buffer_get_start_iter(b,&a);if(!gtk_text_iter_forward_search(&a,t,0,&s,&e,NULL))return FALSE;GdkRectangle r,q;gtk_text_view_get_iter_location(GTK_TEXT_VIEW(v),&s,&r);gtk_text_iter_forward_lines(&e,nlines-1);if(!gtk_text_iter_ends_line(&e))gtk_text_iter_forward_to_line_end(&e);gtk_text_view_get_iter_location(GTK_TEXT_VIEW(v),&e,&q);int x,y;gtk_text_view_buffer_to_window_coords(GTK_TEXT_VIEW(v),GTK_TEXT_WINDOW_WIDGET,r.x,r.y,&x,&y);double ox,oy;at(v,0,0,&ox,&oy);hx=ox+x;hy=oy+y;hw=MAX(q.x-r.x,hmin);hh=q.y+q.height-r.y;for(int i=1;i<=8;i++){ha=i/8.0;if(capa<1)capa=fmin(1,capa+1.0/12);frame();}return TRUE;}
static void cardin(const char*t,const char*s,double sec,gboolean fadein){g_strlcpy(ct,t,sizeof ct);g_strlcpy(cs,s,sizeof cs);if(fadein)for(int i=1;i<=12;i++){card=i/12.0;frame();}card=1;hold(sec);}
static void cardout(void){for(int i=11;i>=0;i--){card=i/12.0;frame();}}
static void vols(void){scanner_refresh_volumes(w);for(int i=0;;){GtkListBoxRow*r=gtk_list_box_get_row_at_index(GTK_LIST_BOX(w->scanner_volumes_list),i);if(!r)break;const char*p=g_object_get_data(G_OBJECT(gtk_list_box_row_get_child(r)),"volume_path");if(g_str_has_prefix(p,"/Volumes/Photo Archive"))i++;else gtk_list_box_remove(GTK_LIST_BOX(w->scanner_volumes_list),GTK_WIDGET(r));}}
static void scan(void){press(w->scanner_start_button,.7);g_signal_emit_by_name(w->scanner_start_button,"clicked");int n=0;while(w->current_scanner_scan&&n++<900)frame();if(w->current_scanner_scan)g_error("scan slow");hold(.4);GtkTextBuffer*b=gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->scanner_results_text));GtkTextIter a,z;gtk_text_buffer_get_bounds(b,&a,&z);char*t=gtk_text_buffer_get_text(b,&a,&z,0);g_print("--- results @%.1fs\n%s\n",nf/(double)FPS,t);g_free(t);}
static void sql(const char*q){sqlite3*db;char*e=NULL;sqlite3_open("/Volumes/Demo/db/FileTracker/Photo Archive.db",&db);if(sqlite3_exec(db,q,0,0,&e))g_error("%s",e);sqlite3_close(db);}
#define VICTIM "/Volumes/Photo Archive/2024/Iceland/IMG_1183.jpg"
static void damage(void){struct stat sb;if(stat(VICTIM,&sb))g_error("victim");struct timespec ts[2]={sb.st_atimespec,sb.st_mtimespec};FILE*f=fopen(VICTIM,"r+b");fseek(f,sb.st_size/2,0);for(int i=0;i<512;i++)fputc(0,f);fclose(f);utimensat(AT_FDCWD,VICTIM,ts,0);
 f=fopen("/Volumes/Photo Archive/2025/Kyoto/IMG_1290.jpg","ab");fputs("edited",f);fclose(f);
 g_mkdir_with_parents("/Volumes/Photo Archive/2026/Beach Day",0755);for(int i=0;i<12;i++){char p[200];snprintf(p,200,"/Volumes/Photo Archive/2026/Beach Day/IMG_%d.jpg",1401+i);f=fopen(p,"wb");for(int j=0;j<200000+i*9000;j++)fputc((j*31+i*7)&255,f);fclose(f);}}
static GtkWidget*headbtn(GtkWidget*tree,int c){return gtk_tree_view_column_get_button(gtk_tree_view_get_column(GTK_TREE_VIEW(tree),c));}
static void cell(GtkWidget*tree,GtkTreePath*p,int c,double fx,double*x,double*y){GdkRectangle r;gtk_tree_view_get_cell_area(GTK_TREE_VIEW(tree),p,gtk_tree_view_get_column(GTK_TREE_VIEW(tree),c),&r);int X,Y;gtk_tree_view_convert_bin_window_to_widget_coords(GTK_TREE_VIEW(tree),r.x+r.width*fx,r.y+r.height/2,&X,&Y);double ox,oy;at(tree,0,0,&ox,&oy);*x=ox+X;*y=oy+Y;}
// drags a divider to the right (left if by is negative)
static void dragpane(GtkWidget*v,int by){GtkPaned*q=GTK_PANED(v);int from=gtk_paned_get_position(q);double x,y;at(v,0,.4,&x,&y);go(x+from+1,y,.8);hold(.3);click();for(int i=1;i<=36;i++){int d=by*ez(i/36.0);gtk_paned_set_position(q,from+d);px=x+from+1+d;if(capa<1)capa=fmin(1,capa+1.0/12);frame();}}
static GtkTreePath*found;static gboolean pick(GtkTreeModel*m,GtkTreePath*p,GtkTreeIter*i,gpointer d){(void)d;char*s=NULL;gtk_tree_model_get(m,i,TV_COL_PATH,&s,-1);gboolean y=s&&!strcmp(s,VICTIM);g_free(s);if(y)found=gtk_tree_path_copy(p);return y;}

int main(void){
  setlocale(LC_NUMERIC,""); snprintf(db_dir_path,sizeof db_dir_path,"%s/db/FileTracker",getenv("HOME")); load_ignore_list();
  GtkApplication*app=gtk_application_new("com.filetracker.demo",G_APPLICATION_NON_UNIQUE); the_app=app;
  g_signal_connect(app,"startup",G_CALLBACK(startup),NULL); g_signal_connect(app,"activate",G_CALLBACK(activate),NULL);
  GError*err=NULL; if(!g_application_register(G_APPLICATION(app),NULL,&err))g_error("%s",err->message); g_application_activate(G_APPLICATION(app));
  w=app_windows->data; gtk_window_set_default_size(GTK_WINDOW(w->window),1640,900); gtk_paned_set_position(GTK_PANED(gtk_widget_get_ancestor(w->summary_details_text,GTK_TYPE_PANED)),800); app_window_show_page(w,"scanner"); vols(); pt=gtk_widget_paintable_new(w->window); icon=gdk_texture_new_from_filename(getenv("DEMO_ICON"),NULL);
  gint64 t0=g_get_monotonic_time(); while(g_get_monotonic_time()-t0<2500000)g_main_context_iteration(NULL,FALSE);
  g_print("window %dx%d\n",gdk_paintable_get_intrinsic_width(pt),gdk_paintable_get_intrinsic_height(pt));
  ff=popen(getenv("FFCMD"),"w"); double x,y;

  cardin("File Tracker "FT_VERSION,"Are the files on your archive drives\nstill the files you put there?",3.6,FALSE);
  say("<b>1. Baseline.</b>  Record a SHA-256 checksum for every file"); hold(.2); cardout(); hold(.8);
  row(w->scanner_volumes_list,"Photo Archive");
  press(w->scanner_note_text,.6); typebuf(w->scanner_note_text,"Initial baseline"); hold(.3);
  scan(); at(w->scanner_results_text,.3,.4,&x,&y); cam(1.7,x,y,.9); linebox(w->scanner_results_text,"New:",1); hold(2.2); unbox(); cam(1,0,0,.8);
  sql("UPDATE meta SET last_date_verify=datetime(last_date_verify,'-91 days'),last_checksum_verify_date=datetime(last_checksum_verify_date,'-91 days')");
  damage(); refresh_all_database_combos(w);
  cardin("Three months later…","One photo has been silently damaged on the drive.\nSame name. Same size. Same date. Nothing looks wrong.",4.6,TRUE);
  gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->scanner_results_text)),"",-1); gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->scanner_note_text)),"",-1);
  gtk_progress_bar_set_fraction(w->scanner_progress_bar,0);
  say("<b>2. Verify.</b>  Scan the drive again and compare every file with its record"); hold(.2); cardout();
  press(w->scanner_note_text,.5); typebuf(w->scanner_note_text,"Quarterly full check"); hold(.2);
  scan(); at(w->scanner_results_text,.3,.45,&x,&y); cam(1.7,x,y,.9); say("One corrupt file found, among more than 300"); linebox(w->scanner_results_text,"Corrupt:",1); hold(2.8); unbox();
  {GtkAdjustment*a=gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(w->scanner_results_text));double t=gtk_adjustment_get_upper(a)-gtk_adjustment_get_page_size(a),f=gtk_adjustment_get_value(a);for(int i=1;i<=18;i++){gtk_adjustment_set_value(a,f+(t-f)*ez(i/18.0));frame();}}
  if(linebox(w->scanner_results_text,"Errors and corruption are listed in:",2)){say("Problems are also written to a text file. A clean scan creates none"); hold(3); unbox();}
  cam(1,0,0,.8);

  summary_refresh_databases(w); say("<b>3. Review.</b>  Summary separates files you edited from files that went bad"); page("Summary","summary");
  for(int i=0;i<10;i++){gtk_combo_box_set_active(GTK_COMBO_BOX(w->summary_db_combo),i);char*t=gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(w->summary_db_combo));if(t&&!strcmp(t,"Photo Archive.db"))break;}
  hold(.5); GtkTreePath*p=gtk_tree_path_new_first(); cell(w->summary_tree,p,1,.5,&x,&y); go(x,y,.7); click(); gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(w->summary_tree)),p); hold(.4);
  at(w->summary_details_text,.5,.2,&x,&y); cam(1.6,x,y,.9); linebox(w->summary_details_text,"Changed:",2); hold(3.4); unbox(); cam(1,0,0,.8);

  treeview_reset_filter(w); gtk_list_box_unselect_all(GTK_LIST_BOX(w->treeview_drive_list)); w->treeview_db_file[0]=0; say("<b>4. Locate.</b>  TreeView shows exactly which file is damaged"); page("TreeView","treeview"); gtk_list_box_unselect_all(GTK_LIST_BOX(w->treeview_drive_list)); w->treeview_db_file[0]=0;
  row(w->treeview_drive_list,"Photo Archive"); hold(.6);
  say("Drag the divider to see long drive names. The app remembers the width"); dragpane(w->treeview_drives_paned,60); hold(2);
  say("The Corrupt filter leaves only the damaged file");
  press(w->treeview_filter_toggles[TV_FILTER_CORRUPT],.7); gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w->treeview_filter_toggles[TV_FILTER_CORRUPT]),TRUE); hold(.8);
  gtk_tree_model_foreach(gtk_tree_view_get_model(GTK_TREE_VIEW(w->treeview_tree)),pick,NULL); if(!found)g_error("victim row");
  cell(w->treeview_tree,found,0,.5,&x,&y); go(x,y,.7); click(); gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(w->treeview_tree)),found);
  hold(.5); cam(1.3,1640,y+40,.8); say("Its original checksum is kept, so you can find an intact copy"); hmin=304; linebox(w->treeview_details_text,"SHA-256:",1); hmin=150; hold(3.2); unbox(); cam(1,0,0,.8);
  char sum[HASH_SIZE]=""; {sqlite3*db;sqlite3_stmt*st;sqlite3_open("/Volumes/Demo/db/FileTracker/Photo Archive.db",&db);sqlite3_prepare_v2(db,"select checksum from files where full_path='"VICTIM"'",-1,&st,0);if(sqlite3_step(st)==SQLITE_ROW)g_strlcpy(sum,(const char*)sqlite3_column_text(st,0),sizeof sum);sqlite3_finalize(st);sqlite3_close(db);}

  say("<b>5. Recover.</b>  DupeFinder searches every drive for that checksum"); page("DupeFinder","dupes");
  gtk_combo_box_set_active(GTK_COMBO_BOX(w->dupe_search_by_combo),1); hold(.4); press(w->dupe_search_entry,.6);
  gtk_editable_set_text(GTK_EDITABLE(w->dupe_search_entry),sum); hold(.6);
  GtkWidget*fb=need(w->window,"Find Duplicates"); press(fb,.6); g_signal_emit_by_name(fb,"clicked"); hold(.6);
  at(w->dupe_results_tree,.3,.1,&x,&y); cam(1.5,x,y,.8); say("The backup drive has a copy. Drives don't need to be connected to search"); {GtkTreeModel*m=gtk_tree_view_get_model(GTK_TREE_VIEW(w->dupe_results_tree));GtkTreeIter i;for(gboolean k=gtk_tree_model_get_iter_first(m,&i);k;k=gtk_tree_model_iter_next(m,&i)){char*d;gtk_tree_model_get(m,&i,1,&d,-1);if(strstr(d,"Backup")){GtkTreePath*q=gtk_tree_model_get_path(m,&i);double X,Y;cell(w->dupe_results_tree,q,0,0,&x,&y);cell(w->dupe_results_tree,q,1,1,&X,&Y);hx=x;hw=X-x;hy=y-9;hh=18;for(int j=1;j<=8;j++){ha=j/8.0;frame();}}g_free(d);}} hold(3.6); unbox(); cam(1,0,0,.7);

  cardin("Restore the good copy","Copy it over the damaged file, then scan again.",2.8,TRUE);
  {char*a[]={"/bin/cp","-p","/Volumes/Photo Archive Backup/2024/Iceland/IMG_1183.jpg",VICTIM,NULL};int rc=1;g_spawn_sync(NULL,a,NULL,0,NULL,NULL,NULL,NULL,&rc,NULL);if(rc)g_error("cp");}
  app_window_show_page(w,"scanner"); gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->scanner_results_text)),"",-1);gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->scanner_note_text)),"After restore",-1); gtk_progress_bar_set_fraction(w->scanner_progress_bar,0);
  say("<b>6. Confirm.</b>  The contents match the original checksum again"); hold(.2); cardout(); hold(.3);
  scan(); at(w->scanner_results_text,.3,.4,&x,&y); cam(1.7,x,y,.9); linebox(w->scanner_results_text,"Corrupt:",1); hold(2.6); unbox(); cam(1,0,0,.6);
  cardin("File Tracker "FT_VERSION,"Know your archive is intact.\n\ngithub.com/dmetzger57/file_tracker\n<span size='75%'>Free and open source. For Apple silicon Macs with macOS 27.3 or later.</span>",5,TRUE);
  int rc=pclose(ff); g_print("frames %ld = %.1fs, ffmpeg %d\n",nf,nf/(double)FPS,rc); return rc;
}
