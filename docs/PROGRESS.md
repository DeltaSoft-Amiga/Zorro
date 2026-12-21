# Zorro – πρόοδος (Σαββατοκύριακο 18–19/12/2026)

## Έγινε και δοκιμάστηκε (στο Zorro-Test, A4000/040 emulation)
- Λίστα και εικονίδια (Ctrl+1/Ctrl+2), με τα δικά τους .info εικονίδια ή τα def_* του συστήματος, split κάθετο/οριζόντιο, Places/Devices/Bookmarks, auto refresh
- Αντιγραφή, μετακίνηση, διαγραφή, μετονομασία και νέος φάκελος σε worker process, με παράθυρο για συγκρούσεις
- Αρχεία: browse lha/zip κ.λπ. μέσω xadmaster, προσάρτηση ADF/HDF με DAControl, copy-out, Extract Here, Compress (LhA/Zip)
- FTP και SFTP (libssh2 + AmiSSL, πάνω σε οποιοδήποτε bsdsocket stack): browse, αναδρομικό download/upload, delete, rename, mkdir, known_hosts με fingerprint
- Preview για εικόνες (datatypes) και κείμενο, ARexx port ZORRO, ρυθμίσεις στο ENVARC:Zorro/Zorro.prefs
- Εικονίδιο προγράμματος (dist/Zorro.info)

- Πακέτο διανομής release/Zorro-0.2.lha (release build χωρίς debug, Install-Zorro, Zorro.guide, εικονίδια): ο Installer δοκιμάστηκε στο Zorro-Test, εγκατάσταση στο SYS:Utilities, και το Zorro.guide ανοίγει στο MultiView

## Εκκρεμεί
- Catalogs και μεταφράσεις (π.χ. ελληνικά)
- Μετρήσεις απόδοσης / assembly
- Μερικά εικονίδια του συστήματος (Clock, MultiView, Printer) εμφανίζονται ως τελεία: το ίδιο φαίνεται και στο dock του Workbench, θέλει έλεγχο
- Εγκατάσταση στο WorkBenchP32 μαζί με τον χρήστη

## Σημειώσεις
- Στο FS-UAE η κάρτα A2065 δεν δουλεύει με JIT, γι' αυτό το test config τρέχει με jit_compiler = 0
- Χρειάζεται ρύθμιση ζώνης ώρας στο Prefs/Locale (ή το ENV:Zorro/UTCOffset) για σωστή ώρα στους servers

## 21/12/2026 – Επιφάνεια (desktop mode), έκδοση 0.3
Έγινε και δοκιμάστηκε στο Zorro-Test (OS 3.2, ψυχρή εκκίνηση με τον Installer):
- `Zorro DESKTOP` (ή tool type DESKTOP): backdrop παράθυρο πάνω από το Workbench, με τους δίσκους και τα left-out εικονίδια στις θέσεις τους. Η διάταξη είναι ίδια με του Workbench: πρώτα ο δίσκος εκκίνησης, όσα πέφτουν πάνω σε άλλα μπαίνουν στην αριστερή στήλη. Έχει ταπετσαρία και γραμματοσειρά από τα prefs του Workbench
- Επιλογή, lasso, μετακίνηση, Snapshot, Clean Up, Put Away, Information, Execute Command
- Οι φάκελοι ανοίγουν στο παράθυρο αρχείων. Το κλείσιμό του μόνο το κρύβει, και ένα δεύτερο Zorro δίνει τον φάκελό του στο Zorro που ήδη τρέχει
- AppIcons (π.χ. BenchTrash) και μενού Tools (AppMenuItems) μέσω SetFunction patches στο workbench.library. Τα stubs μένουν σε δημόσια μνήμη, ώστε να είναι ασφαλής η έξοδος του Zorro
- Drag & drop: σε δίσκο ή φάκελο γίνεται αντιγραφή, στο παράθυρο αρχείων αντιγραφή στον φάκελό του, σε AppIcon ή AppWindow στέλνεται AppMessage, σε πρόγραμμα ξεκινά με ορίσματα
- Ο Installer ρωτά πώς να ξεκινά το Zorro (επιφάνεια, παράθυρο ή καθόλου) και γράφει το SYS:WBStartup/Zorro με STARTPRI=100 και WaitForPort

Γνωστά όρια:
- Τα AppIcons που φτιάχτηκαν όσο δεν έτρεχε η επιφάνεια δεν φαίνονται μέχρι να ξαναξεκινήσει το πρόγραμμά τους
- Τα περιγράμματα κατά το σύρσιμο φαίνονται μόνο πάνω στην επιφάνεια, όχι πάνω από άλλα παράθυρα
- Δεν έχουν γίνει ακόμα: εικονίδια από θέματα του Linux (GNOME/XFCE), Format/Empty Trash/Leave Out από το μενού, πολλαπλά παράθυρα αρχείων

## 21/12/2026 – Θέματα εικονιδίων από το Linux, έκδοση 0.4
- tools/mktheme.py: μετατρέπει οποιοδήποτε θέμα freedesktop (PNG ή SVG μέσω librsvg, με κληρονομιά θεμάτων) σε 256 χρώματα με διαφάνεια, μαζί με εικόνα «επιλεγμένου»
- tools/amiga/zmktheme: γράφει τα .info με το icon.library
- src/theme.c: View › Icon Theme (Amiga ή τα θέματα στο PROGDIR:Themes), ρύθμιση IconTheme. Αλλάζει φακέλους, δίσκους (ανάλογα με τη συσκευή: DF→δισκέτα, CD, RAM, USB), κάδο και έγγραφα· τα προγράμματα κρατούν τα δικά τους εικονίδια
- Περιλαμβάνονται τα Adwaita (GNOME), Mint-Y (Cinnamon) και Papirus (XFCE/KDE) στα 48 px, με τις άδειές τους
- Ο Installer ρωτά και για το θέμα. Το tools/release.sh φτιάχνει όλη τη διανομή (το Zorro-Test πρέπει να τρέχει)
- Δοκιμάστηκε: εγκατάσταση του Zorro-0.4.lha στο Zorro-Test (Intermediate, Mint-Y), ψυχρή εκκίνηση

Δεν έγινε ακόμα: θέματα στα μικρά εικονίδια της λίστας και της πλαϊνής στήλης (16 px), θέματα σε 32 px για οθόνες χαμηλής ανάλυσης

## 21/12/2026 – Έκδοση 0.5
- Μικρά εικονίδια θέματος (16 px) στη λίστα και στην πλαϊνή στήλη. Όπου το θέμα τα έχει μονόχρωμα, χρησιμοποιείται το μεγάλο, σμικρυμένο
- Leave Out on Desktop (μενού Project, ARexx CMD LEAVEOUT), Format Disk και Empty Trash στο μενού Icons της επιφάνειας
- Πολλά παράθυρα αρχείων (ZWinCtx): Project › New Window. Η επιφάνεια ανοίγει ένα παράθυρο ανά φάκελο, όπως το Workbench. Το Zorro τερματίζει με το τελευταίο παράθυρο, εκτός αν τρέχει η επιφάνεια
- Διορθώσεις: το «as List» (Ctrl+1) άλλαζε το θέμα (σφάλμα της 0.4). Η στήλη Type έμενε «File» μετά από αλλαγή από εικονίδια σε λίστα
- Το aclick κρατά πατημένο το κουμπί στο MOVE, οπότε τα μενού δοκιμάζονται πλέον αυτόματα
- Δοκιμάστηκε στο Zorro-Test: Installer του Zorro-0.5.lha, ψυχρή εκκίνηση, 3 παράθυρα, κλείσιμο, ειδοποιήσεις αλλαγών, αλλαγή θέματος με 2 παράθυρα, Leave Out, Empty Trash, Format (το RAM αποκλείεται)

Δεν έγινε ακόμα:
- Τα AppIcons που φτιάχτηκαν πριν ξεκινήσει η επιφάνεια χάνονται
- Τα περιγράμματα κατά το σύρσιμο φαίνονται μόνο πάνω στην επιφάνεια
- Το Format δεν δοκιμάστηκε σε πραγματική δισκέτα

## 21/12/2026 – SMB, έκδοση 0.6
- SMB 2/3 με τη libsmb2 7.0.0 (LGPL-2.1, tools/build-libsmb2.sh): smb://user@host/share/path, και smb://host/ που δείχνει τα shares (μέσω IPC$). Σύνδεση DOMAIN;user, guest/anonymous χωρίς κωδικό
- src/smb.c: socket ανά διεργασία (zsock_base), fcntl/select πάνω στο bsdsocket.library, ανάγνωση μέχρι το μέγεθος του αρχείου (ο server του impacket απαντά λάθος σε ανάγνωση μετά το τέλος)
- Διόρθωση στη libsmb2 (third_party/libsmb2/guest-nosign.patch): δεν υπογράφει συνεδρίες guest, που δεν έχουν κλειδί. Επιπλέον ο guest συνδέεται με SMB 3.0.2, επειδή στο 3.1.1 το tree connect υπογράφεται πάντα
- FTP/SFTP/SMB: ονόματα με χαρακτήρες εκτός Latin-1 (π.χ. ελληνικά) μένουν σε UTF-8, ώστε να ανοίγουν και να αντιγράφονται. Πριν γίνονταν «????» και αποτύγχαναν
- Η διανομή περιέχει Licences/libsmb2.txt και Licences/libssh2.txt
- Δοκιμάστηκε στο Zorro-Test με πραγματικό Samba 4.19 (από το πακέτο του Ubuntu, χωρίς εγκατάσταση, ~/Amiga/tools/sambaserver.sh, θύρα 4446): λίστα shares, περιήγηση, λήψη/αποστολή 300 KB ίδια byte προς byte, αναδρομική λήψη και αποστολή φακέλων (και με ελληνικό όνομα), New Folder, Delete, guest

Δεν έγινε ακόμα:
- Για δημόσια διανομή: η LGPL ζητά ο χρήστης να μπορεί να ξαναλινκάρει με άλλη libsmb2, δηλαδή ανοιχτός κώδικας του Zorro ή διάθεση των object files
- Δεν δοκιμάστηκε σε Windows ή σε NAS

## 21/12/2026 – Ταχύτητα σε σύγκριση με το Workbench
- Μέτρηση με ARexx (tools/bench, αποτελέσματα στο docs/BENCHMARK.md): το Zorro δείχνει έναν φάκελο 9 έως 37 φορές γρηγορότερα από το Workbench 3.2 και τελειώνει και τα εικονίδια σε ίσο ή λιγότερο χρόνο
- Η πρώτη μέτρηση έδειξε ότι τα εικονίδια στο παρασκήνιο τελείωναν πιο αργά από το Workbench (8,9 s έναντι 4 s). Διορθώθηκε: επανασχεδίαση μόνο του κελιού που αλλάζει, όριο χρόνου 30 ms αντί για σταθερό αριθμό, συνεχής δουλειά όσο δεν περιμένει είσοδος. Τώρα 3,3 s, ενώ στο C από 4,3 s έπεσε στα 0,65 s
- Νέα εντολή ARexx BUSY (1 όσο φορτώνονται τύποι και εικονίδια)
- Μνήμη: η επιφάνεια με ένα παράθυρο πιάνει περίπου 1,2 MB. Ένα παράθυρο σε φάκελο με 100 εικονίδια θέλει 150 KB, όταν του Workbench θέλει 1075 KB

## 21/12/2026 – Split panes που δουλεύουν σωστά, σύρσιμο αρχείων, έκδοση 0.7
Ο χρήστης δοκίμασε το split και ανέφερε: δεν αντέγραφε από το ένα panel στο άλλο, δεν έσερνε αρχεία, δεν φαινόταν ποιο panel ήταν ενεργό, δεν άλλαζε φάκελο.
- Αιτία για τα τρία από αυτά: ένα κλικ στο κενό μέρος ενός panel δεν το έκανε ενεργό (ο listbrowser δεν στέλνει τίποτα τότε, ούτε GADGETDOWN). Ένα άδειο panel δεν γινόταν ποτέ ενεργό, έτσι τα Places, η διεύθυνση και το Ctrl+V πήγαιναν στο άλλο. Τώρα κάθε πάτημα στο panel το ενεργοποιεί (ZACTIVE_CODE από την υποκλάση)
- Το ενεργό panel έχει κεφαλίδα με το χρώμα της επιλογής (μπλε) και λευκά γράμματα
- Σύρσιμο αρχείων (src/dnd.c): υποκλάση του listbrowser. Πάτημα σε επιλεγμένη γραμμή και κίνηση στο πλάι (ή έξω από τη λίστα) ξεκινά το σύρσιμο. Στην προβολή εικονιδίων, οποιαδήποτε κίνηση πάνω από 5 pixel. Δείκτης με φύλλο χαρτιού όσο σέρνεις
- Άφημα: στο άλλο panel, σε φάκελο μέσα σε panel (λίστα ή εικονίδια), σε άλλο παράθυρο του Zorro, σε δίσκο/φάκελο της επιφάνειας, σε AppWindow. Αντιγραφή, Shift = μετακίνηση, δεξί κουμπί = ακύρωση. Και τα εικονίδια της επιφάνειας πάνε πλέον στο panel ή στον φάκελο κάτω από τον δείκτη
- Νέο παράθυρο: αν ο τελευταίος φάκελος δεν υπάρχει πια, ανοίγει στο SYS: με μήνυμα στη γραμμή κατάστασης, όχι με requester που μπλοκάρει
- Παγίδες BOOPSI που βρέθηκαν: GMR_MEACTIVE = 0 (δεν ελέγχεται με &). Υποκλάση listbrowser πρέπει να σχεδιάζει μόνη της μετά από OM_SET/OM_UPDATE (η υπερκλάση σχεδιάζει μόνο αν OCLASS(o) == cl)
- Εργαλείο δοκιμών: το aclick δέχεται SHIFT
- Δοκιμάστηκε στο Zorro-Test (με κλικ μέσω aclick): ενεργοποίηση άδειου panel, Places στο ενεργό panel, διπλό κλικ σε φάκελο, σύρσιμο λίστα→panel, λίστα→φάκελος (και όριο γραμμής), πολλά επιλεγμένα (με φάκελο), εικονίδια→φάκελος σε λίστα, panel→δίσκος της επιφάνειας, Shift = μετακίνηση. release/Zorro-0.7.lha

Δεν έγινε ακόμα:
- Άφημα πάνω στα Places

Συμπλήρωμα (ο χρήστης επιβεβαίωσε ότι η κάθετη επιλογή δεν δούλευε): ο listbrowser του 3.2 δεν έχει drag-select. Υλοποιήθηκε στην υποκλάση (sweep_to): πάτημα σε μη επιλεγμένη γραμμή + κίνηση πάνω/κάτω επιλέγει το διάστημα, με αυτόματη κύλιση έξω από τη λίστα (IECLASS_TIMER). Πάτημα σε ήδη επιλεγμένη γραμμή + κίνηση προς οποιαδήποτε μεριά = σύρσιμο της επιλογής. Δοκιμάστηκε: f02–f07, σύρσιμο των 6 στο άλλο panel, κύλιση ως το f40, απλό και διπλό κλικ.

Συμπλήρωμα 2 (ο χρήστης ρώτησε για τα κουμπιά του παραθύρου): δοκιμάστηκαν zoom, αλλαγή μεγέθους, μετακίνηση, depth, close, iconify. Το iconify δεν δούλευε ποτέ: το window.class θέλει WINDOW_AppPort για να βάλει AppIcon. Τώρα κάθε παράθυρο έχει δικό του AppPort (το σήμα του μπαίνει στο gui_sigmask) και εικονίδιο PROGDIR:Zorro.info. Δοκιμάστηκε iconify → AppIcon «Zorro» στην επιφάνεια → διπλό κλικ → το παράθυρο ξανανοίγει στους ίδιους φακέλους και τα κλικ/σύρσιμο δουλεύουν.
- Zoom = μεγιστοποίηση (ζήτησε ο χρήστης): WA_Zoom με όλη την οθόνη κάτω από τη γραμμή τίτλου (ή 3/4 κεντραρισμένο, αν το παράθυρο ήδη τη γεμίζει). Όταν είναι μεγιστοποιημένο, το gui_save_state δεν αποθηκεύει το μέγεθος (WFLG_ZOOMED), για να μένει το κανονικό. Δοκιμάστηκε: μεγιστοποίηση και επαναφορά στην ίδια θέση.

## 0.8 (21.12.2026) — ποντίκι, συντομεύσεις, απαιτούμενα προγράμματα

- Ροδάκι: κυλάει το panel κάτω από τον δείκτη. Στο icon view μέσω `GM_HANDLESCROLL` (V47), με ενημέρωση του scroller στο `grid_idle`. Στη λίστα, fallback στο rawkey 0x7A/0x7B: `LISTBROWSER_Top` ±3.
- Μεσαίο κουμπί πάνω σε φάκελο: τον ανοίγει στο άλλο panel (split) ή σε νέο παράθυρο. Στο FS-UAE το μεσαίο κουμπί το παίρνει ο emulator, γι' αυτό η δοκιμή έγινε με το aclick MIDDLE.
- Κουμπιά 4/5 (NewMouse rawkey 0x7E/0x7F): Back/Forward στο panel κάτω από τον δείκτη.
- Πλήκτρα:
  - Del → Trashcan του δίσκου (`fileops_trash`, `find_trash`: `WBGARBAGE`); Shift+Del → οριστική διαγραφή.
  - Ctrl+N → νέο παράθυρο.
  - Alt+Return → `WBInfo`. Στο FS-UAE το Alt+Return του host αλλάζει fullscreen, οπότε δοκιμάστηκε με ARexx `KEY 68 16`.
  - Help → `PROGDIR:Zorro.guide`.
  - Ctrl+L → μαρκάρει όλη τη διαδρομή (`STRINGA_Mark`), ώστε η πληκτρολόγηση να την αντικαθιστά.
- Νέα CMD: `TRASH`, `INFO`, `HELP`, `REQUIREMENTS`. Μενού: Information, Manual, Requirements, Move to Trash, Delete (Shift+Del).
- `deps.c`: όταν λείπει κάτι (TCP/IP, AmiSSL, XAD, DAControl, LhA, Zip), εμφανίζεται μήνυμα με το τι είναι, σε τι χρειάζεται και από πού το βρίσκεις. Project > Requirements δείχνει τη λίστα.
- Installer: ελέγχει TCP/IP stack, AmiSSL (και στο `AmiSSL:Libs`), XAD, DAControl, LhA και Zip, και εμφανίζει ένα μήνυμα με ό,τι λείπει.
- Bug: κλικ σε γραμμή που είναι ήδη επιλεγμένη. Η listbrowser του 3.2 μένει active μετά το `SELECTUP` χωρίς να στέλνει τίποτα. Η υποκλάση πλέον τερματίζει με `ZCLICK_CODE`, που αφήνει επιλεγμένη μόνο αυτή τη γραμμή και ενεργοποιεί το panel.
- Bug: τα `gui_flash` μηνύματα δεν έσβηναν ποτέ. Τώρα τα σβήνει το `gui_flash_tick()` από τον timer.
- Προσοχή: το `sprintf` του libnix θεωρεί το `%d` 16-bit. Για αριθμούς: `%ld` με cast σε `long`.
- aclick: `WHEELUP`, `WHEELDOWN`, `MIDDLE`, `BACK`, `FORWARD`.

## Δοκιμή σε βασικό AmigaOS 3.2 (21.12.2026)

- Το Zorro-Test έχει πολλά πρόσθετα: MagicMenu, popupmenu.library, MUI, Picasso96/RTG, Roadshow/MiamiDx, AmiSSL, XAD/XFD, LhA, Zip, newicon, FBlit, WBDock, ClickNot κ.ά. Τα AsyncWB, AutoArrangeIcons, MenuTools, RAWBInfo, DefIcons και AssignWedge είναι μέρος του βασικού 3.2.
- Νέο μηχάνημα **Zorro-Clean** (`~/FS-UAE/Zorro-Clean`): καθαρό 3.2 από τα ADF του CD, στημένο με τα βήματα του επίσημου Installer (`tools/plain32/make.sh ISO DEST`). A1200, 68020, 2 MB chip + 8 MB fast, AGA 640×256, χωρίς δίκτυο. Μοιράζεται το Work: με το Zorro-Test. Εκκίνηση: `amictl.py start ~/FS-UAE/Zorro-Clean/zorro-clean.fs-uae`. Εκεί το aclick θέλει συντεταγμένες οθόνης 640×256.
- Παγίδες κατά το στήσιμο:
  - Τα protection bits των ADF (`.xdfmeta`) πρέπει να γίνουν `.uaem`, αλλιώς το Startup-sequence σταματά στο `MakeLink RAM:ENV` με «invalid object lock».
  - Τα MMULibs δεν δουλεύουν σε εξομοιωμένο 040 χωρίς MMU. Χωρίς CPU library όμως το 3.2 δεν δέχεται 040, γι' αυτό επιλέχθηκε 68020.
  - Ο Installer παίρνει DAControl και trackfile.device από τη δισκέτα DiskDoctor, άρα υπάρχουν στο βασικό 3.2.
- Το βασικό 3.2 δεν έχει TCP/IP stack, AmiSSL, XAD, LhA ή Zip.
- Το Zorro 0.8 τρέχει εκεί: λίστα, εικονίδια, Requirements.
- Το μήνυμα του installer για όσα λείπουν δεν χωρούσε σε 640×256. Έγινε σύντομο.
- Παρατηρήσεις για 640×256 (για αργότερα):
  - γραμμές λίστας 17px με font 8px, οπότε φαίνονται λίγες γραμμές·
  - κόβονται η στήλη Modified και τα ονόματα στα Places.
- Δεξί κλικ σήμερα: δεν υπάρχει context menu. Στο βασικό WB εμφανίζεται η μπάρα μενού. Με το MagicMenu εμφανίζεται όλο το μενού στο σημείο του δείκτη.

## Μενού δεξιού κλικ (21.12.2026)

- Ζήτησε ο χρήστης: μενού στο δεξί κουμπί, όπως στα σύγχρονα συστήματα.
- `src/ctxmenu.c`: δικό του borderless παράθυρο στη θέση του δείκτη, με τα χρώματα μενού της οθόνης (BARBLOCKPEN/BARDETAILPEN, FILLPEN για το επιλεγμένο). Έχει διαχωριστικά, συντομεύσεις δεξιά, check marks, και θολά (ghosted) τα ανενεργά. Δεν χρειάζεται popupmenu.library ή MagicMenu, άρα δουλεύει και σε βασικό 3.2. Φεύγει πάνω ή αριστερά αν δεν χωράει.
- Χρήση: κρατάς το κουμπί, πας στο στοιχείο και αφήνεις· ή γρήγορο κλικ, και το μενού μένει ανοιχτό για αριστερό/δεξί κλικ ή βελάκια + Return. Esc ή κλικ αλλού το κλείνει.
- Πώς πιάνεται το δεξί κουμπί: το `WFLG_RMBTRAP` ακολουθεί τον δείκτη (`rmb_track`, με `WA_ReportMouse` + `IDCMP_MOUSEMOVE`). Πάνω σε pane ή εικονίδιο της επιφάνειας το Zorro παίρνει το κουμπί· αλλού (toolbar, Places, γραμμή τίτλου, άδεια επιφάνεια) εμφανίζεται κανονικά η μπάρα μενού. Αποφεύχθηκε το `IDCMP_MENUVERIFY`, γιατί κρατά τα μενού όλης της οθόνης όσο το Zorro είναι απασχολημένο (π.χ. με ανοιχτό requester).
- Σε αρχείο/φάκελο: Open, Open in New Window / Other Pane, Open with Workbench, Cut, Copy, Copy/Move to Other Pane, Rename, Move to Trash, Delete, Extract Here (αρχεία συμπίεσης), Compress, Leave Out, Information. Αν η γραμμή δεν είναι επιλεγμένη, γίνεται αυτή η επιλογή· αλλιώς το μενού δουλεύει σε όλη την επιλογή.
- Σε κενό χώρο: New Folder, Paste (ανενεργό αν το πρόχειρο είναι άδειο), Select All, Reload, View as List/Icons, Show Icon Files, Split View, Sort by …, Open Shell Here (NewShell στον φάκελο).
- Επιφάνεια (`icon_menu` στο desktop.c): Open, Information, Snapshot, Put Away, Format Disk, Empty Trash, ανάλογα με το εικονίδιο. Δουλεύει και όταν ενεργό είναι ένα παράθυρο του Zorro (`desktop_icon_at`, με έλεγχο layer ώστε να μην πιάνει εικονίδιο κάτω από παράθυρο).
- Δοκιμάστηκαν στο Zorro-Test (με MagicMenu): μενού σε γραμμή λίστας και σε εικονίδιο του icon view, Open in Other Pane, κράτημα + άφημα σε View as Icons, κενός χώρος (ανοίγει προς τα πάνω), Information από εικονίδιο της επιφάνειας ενώ ήταν ενεργό το παράθυρο, μπάρα μενού πάνω από τα Places, Open Shell Here με τα πλήκτρα.
- Δεν έγινε: μενού στα Places, «Open With» με επιλογή προγράμματος.
- Μετά τη δοκιμή του χρήστη στο WorkBenchP32 (χωρίς MagicMenu): το δεξί κλικ «δεν δούλευε στην επιφάνεια». Η άδεια επιφάνεια έδειχνε ακόμα τη μπάρα μενού, και μετά την εκκίνηση ή όταν έκλεινε ένα παράθυρο δεν υπήρχε ενεργό παράθυρο να πάρει το κουμπί. Τώρα: μενού και σε κενό χώρο της επιφάνειας (File Manager, Open Shell, Execute Command, Select All Icons, Clean Up, Snapshot All, Update, About). Η επιφάνεια ανοίγει με `WA_RMBTrap` και ενεργή, και το `desktop_tick` την ενεργοποιεί όταν δεν είναι ενεργό κανένα παράθυρο. Η μπάρα μενού βγαίνει από τη γραμμή τίτλου της οθόνης.
- Ο χρήστης ρώτησε πώς πάει πίσω: Back / Forward / Parent Folder μπήκαν στην αρχή του μενού κενού χώρου (ανενεργά όταν δεν υπάρχει ιστορικό). Δοκιμάστηκε.

## Μενού και drop στα Places (22.12.2026)

- Δεξί κλικ σε γραμμή των Places: Open, Open in New Window / Other Pane, Paste Here, Open Shell Here, Information, Format Disk (μόνο δίσκοι, όχι RAM), Add to Bookmarks. Σε bookmark: Move Up, Move Down, Remove Bookmark. Σε κενό χώρο ή επικεφαλίδα: Bookmark Current Folder, Reload Places. Η γραμμή φωτίζεται όσο είναι ανοιχτό το μενού.
- Νέα εντολή `CMD_BOOKMARK` (Go > Add Bookmark, Amiga+D, ARexx `CMD BOOKMARK`). Πριν δεν υπήρχε τρόπος να μπει bookmark από το πρόγραμμα, μόνο με επεξεργασία του `ENVARC:Zorro/Bookmarks`.
- Drop: αρχεία σε γραμμή των Places → αντιγραφή εκεί (Shift: μετακίνηση), και σε bookmark διακομιστή. Φάκελοι στον κενό χώρο κάτω από τα Places ή στην επικεφαλίδα Bookmarks → γίνονται bookmarks. Όσο σέρνεις, φωτίζεται η γραμμή-στόχος. Το ίδιο ισχύει για εικονίδια από την επιφάνεια (`gui_drop_target` με `*tp == NULL` και `dest` = γραμμή των Places).
- `places.c`: `places_hit` (οι επικεφαλίδες είναι πιο κοντές, fh+2, από τις γραμμές με εικονίδιο, max(fh,16)+2, οπότε μετράει γραμμή-γραμμή), `places_kind`, `places_bookmark_add/remove/move/pos`, `places_highlight`. `desktop_format(path)` εξάγεται από το desktop.c, `fileops_paste_to(dest)` από το fileops.c.
- Δοκιμάστηκαν στο Zorro-Test: μενού σε δίσκο, Add to Bookmarks, drag φακέλου κάτω από τα Places → bookmark, drag αρχείου σε bookmark → αντιγραφή (με φωτισμό της γραμμής), Move Up, Remove Bookmark, Bookmark Current Folder.
