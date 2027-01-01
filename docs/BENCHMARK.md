# Zorro και Workbench: ταχύτητα

Το συγκριτικό της 1.6 (ταχύτητα, μνήμη, λειτουργίες) είναι στο COMPARISON.md.

Μετρήθηκε στις 21/12/2026 στο Zorro-Test: FS-UAE, A4000 με 68040 **χωρίς JIT**
(το δίκτυο A2065 του FS-UAE δεν δουλεύει με JIT), AmigaOS 3.2, Workbench 3.2.
Ένα πραγματικό 68040/68060 ή PiStorm είναι αρκετές φορές γρηγορότερο. Οι
αναλογίες όμως μένουν ίδιες, αφού και τα δύο προγράμματα τρέχουν στον ίδιο
επεξεργαστή.

## Μέθοδος (tools/bench)
- `mkbench.rexx`: φτιάχνει στο RAM: 500 αρχεία χωρίς εικονίδια (`plain500`)
  και 100 αρχεία με το καθένα το .info του (`icons100`)
- `wbprep.rexx`: αντιγράφει στο RAM: τα SYS:C (150 εντολές χωρίς εικονίδια)
  και SYS:Prefs (με εικονίδια) και φτιάχνει αντίγραφα `_L`. Σε κάθε φάκελο
  αποθηκεύει στο Workbench «Show All Files», και στα `_L` «View by Name»,
  ώστε το Workbench να ανοίγει κατευθείαν με την τελική προβολή
- `bench.rexx`: ανοίγει κάθε φάκελο 3 φορές, με ARexx και TIME('E'):
  - Workbench: `WINDOW ... OPEN` και μετά μια εντολή που απαντιέται μόνο
    αφού το Workbench τελειώσει
  - Zorro: `GO`, και μετά αναμονή ώσπου το `BUSY` να επιστρέψει 0, δηλαδή
    να έχουν βρεθεί οι τύποι αρχείων και να έχουν φορτωθεί τα εικονίδια
    που φαίνονται
- `mem.rexx`: ελεύθερη μνήμη με και χωρίς το Zorro και με ένα παράθυρο
  του Workbench

## Αποτελέσματα (δευτερόλεπτα, μέσος όρος 3 μετρήσεων)

Το Zorro έχει δύο τιμές: πότε εμφανίζονται τα περιεχόμενα (το παράθυρο
δουλεύει ήδη) / πότε τελειώνει και η δουλειά στο παρασκήνιο.

| Φάκελος | WB εικονίδια | WB λίστα | Zorro εικονίδια | Zorro λίστα |
|---|---|---|---|---|
| 500 αρχεία χωρίς .info | 13,1 | 10,8 | 0,44 / 0,45 | 0,29 / 0,29 |
| 100 αρχεία με .info | 3,95 | 4,19 | 0,27 / 3,34 | 0,16 / 0,16 |
| C (150 εντολές) | 2,48 | 2,34 | 0,26 / 0,65 | 0,13 / 0,78 |
| Prefs | 0,90 | 0,95 | 0,09 / 0,96 | 0,08 / 0,15 |

- Το Zorro δείχνει τα περιεχόμενα **9 έως 37 φορές γρηγορότερα**. Εικονίδια
  και τύποι αρχείων έρχονται μετά, χωρίς να μπλοκάρουν το παράθυρο. Το
  Workbench αντίθετα δεν απαντά σε τίποτα ώσπου να τελειώσει
- Ως την πλήρη ολοκλήρωση, το Zorro είναι από περίπου ίσο (Prefs με εικονίδια: 0,96 έναντι 0,90) έως
  37 φορές γρηγορότερο (500 αρχεία). Η λίστα του Zorro δεν διαβάζει καθόλου
  .info, οπότε δεν περιμένει εικονίδια
- Το Zorro φορτώνει μόνο τα εικονίδια που φαίνονται: 72 από τα 100 στο
  icons100. Στο scroll φορτώνει τα υπόλοιπα. Το Workbench τα φορτώνει όλα

Μνήμη:
- Το Zorro ως επιφάνεια με ένα παράθυρο και θέμα εικονιδίων πιάνει περίπου
  1,2 MB, από τα οποία τα 680 KB είναι το ίδιο το πρόγραμμα (με libssh2 και
  libsmb2)
- Ένα παράθυρο του Zorro στο icons100 θέλει 150 KB, ένα του Workbench 1075 KB

## Τι άλλαξε για να φτάσει εδώ (0.6)
Πρώτη μέτρηση: το Zorro εμφάνιζε τα περιεχόμενα αμέσως, αλλά τελείωνε τα
εικονίδια πιο αργά από το Workbench: 8,9 s στο icons100, 4,3 s στο C και
1,9 s στο Prefs. Αιτίες:
- Φόρτωνε 4 εικονίδια και έβρισκε 12 τύπους ανά tick των 100 ms, και μετά
  ξανασχεδίαζε **όλο** το πλέγμα, οπότε το κόστος μεγάλωνε τετραγωνικά
- Η στήλη Type ξαναγραφόταν για όλα τα αρχεία σε κάθε βήμα

Διορθώσεις:
- Σχεδιάζεται μόνο το κελί ή η γραμμή που άλλαξε (grid_redraw_entry)
- Όριο χρόνου (30 ms) αντί για σταθερό αριθμό ανά βήμα, με ρολόι από το
  timer.device (zmillis)
- Όσο υπάρχει δουλειά και δεν περιμένει κανένα σήμα (πληκτρολόγιο, ποντίκι,
  ARexx), ο βρόχος συνεχίζει χωρίς να κοιμάται. Η δουλειά τρέχει με πλήρη
  ταχύτητα, και κάθε κλικ εξυπηρετείται μέσα σε ένα κομμάτι των 30 ms.
  Μετρημένο με `resp.rexx`: όσο φορτώνει το icons100, το Zorro απαντά σε
  ARexx το πολύ σε 0,06 s (37 εντολές μέσα σε 3,3 s)

## Ταχύτητα και μνήμη μετά την 1.4 (24.12.2026)

A1200, 68020 χωρίς JIT, καθαρό 3.2. Εκκίνηση και μνήμη με 4 MB Fast RAM,
φάκελοι με 8 MB. Μνήμη: επιφάνεια με εικόνα φόντου.

| | 1.4 | τώρα |
|---|---|---|
| Εκκίνηση ως επιφάνεια | 5,9-6,3 s | 1,5-1,9 s |
| Νέο παράθυρο (η επιφάνεια έχει ηρεμήσει) | 3,5-3,8 s | 2,0-2,2 s |
| C σε λίστα, με όλους τους τύπους | 3,78 s | 1,08 s |
| Prefs σε λίστα | 1,44 s | 0,82 s |
| 500 αρχεία, λίστα | 2,08 s | 1,60 s |
| 500 αρχεία, εικονίδια | 1,92 s | 1,46 s |
| Μνήμη, μόνο επιφάνεια | 1.266 KB | 745 KB |
| Μνήμη, επιφάνεια και ένα παράθυρο | 1.461 KB | 871 KB |

- Η εικόνα φόντου (περίπου 4 s) διαβάζεται από δική της διεργασία.
- Παράθυρο που ανοίγει αμέσως, όσο φορτώνει ακόμη το φόντο, θέλει 4,5 s· μαζί
  με την εκκίνηση είναι 6,0 s αντί για 8,5 s.
- Το παράθυρο χτίζεται μία φορά, στην τελική του μορφή, αντί για δύο.
- Κάθε αρχείο ενός φακέλου είναι ένα κομμάτι μνήμης αντί για τέσσερα, και
  μέγεθος και ημερομηνία γράφονται χωρίς printf.
- Η στήλη Type σχεδιάζεται μία φορά στο τέλος (ή κάθε δευτερόλεπτο).
- SFTP και SMB είναι τα αρχεία Zorro.sftp και Zorro.smb (src/mod/modapi.h).

## Πραγματική ταχύτητα 68020, μετά την 1.52 (24.12.2026)

A1200, 68020 στα 14 MHz με ακριβείς κύκλους και στο chipset, 1 MB Chip, 64 MB
Fast, οθόνη PAL 640x256, καθαρό 3.2 (`FARM_68020=1`, `tools/farm/speed.py`).
Τα αρχεία είναι στη RAM:. Χρόνοι σε δευτερόλεπτα.

| | 1.52 | τώρα | C:Copy |
|---|---|---|---|
| Αντιγραφή 500 μικρών αρχείων | 47,1 | 33,2 | 27 |
| Αντιγραφή 4 MB | 3,7 | 3,6 | 3,1-3,3 |
| Extract Here, .lha με 200 αρχεία | 38,4 | 14,7 | |
| Extract Here, .zip με 200 αρχεία | 36,8 | 36,7 | |
| Αναζήτηση κειμένου (2,5 MB σε πολλά αρχεία) | 27,1 | 25,7 | |
| ZorroMeter, ποσοστό CPU σε ηρεμία | 11,5 % | 7,0 % | |

Ίδια έμειναν (μέσα στο λάθος της μέτρησης): εκκίνηση 2,9, λίστα του C
0,6 / 1,3 με τους τύπους, 500 αρχεία σε λίστα 1,4, άνοιγμα zip ή lha 1,5,
σύγκριση 500 αρχείων 1,5, ταξινόμηση 0,4.

Μνήμη: επιφάνεια 762 KB, παράθυρο 152, 500 αρχεία σε λίστα 232 (464 byte το
καθένα, τα περισσότερα του listbrowser). ZorroMeter 224 KB, ZorroNet 351,
ZorroUpdate 304. Όλη επιστρέφεται. Δεν άλλαξε από την 1.52.

- Τα .lha τα βγάζει ο δικός μας αναγνώστης (src/lha.c). Το XAD θέλει περίπου
  0,15 s για κάθε αρχείο, όσο μικρό και αν είναι. Ό,τι δεν γνωρίζει ή δεν
  βγαίνει σωστό πάει στο XAD, και τα .zip πάντα.
- Στην αντιγραφή δεν ρωτά αν υπάρχει το αρχείο μέσα σε φάκελο που μόλις
  έφτιαξε, και η λίστα ξαναδιαβάζεται το πολύ στο ένα δέκατο του χρόνου.
- Στην αναζήτηση το 62 % του χρόνου είναι ο handler της RAM:, που ανοίγει τα
  αρχεία. Το κέρδος φαίνεται μόνο σε μεγάλα αρχεία.
- `prof.py` δείχνει πού πάει ο χρόνος, `arcs.py` συγκρίνει όσα βγαίνουν από
  αρχεία με του lha και του unzip.

Για τις δοκιμές: ο MuGuardianAngel μαζί με φάκελο που παρακολουθείται σε δίσκο
του FS-UAE παγώνει το Amiga, και χωρίς Zorro στη μέση αρκεί ένα MakeDir από το
Shell. Οι έλεγχοι μνήμης γίνονται γι' αυτό στη RAM:.

## Εκκίνηση και αντιγραφή: 3.2, 3.9 και CaffeineOS, Zorro 1.81 (1.1.2027)

*English below.*

Όλα τα συστήματα μετρήθηκαν στο ίδιο FS-UAE: A4000, 68040 με JIT, ROM 3.1
(40.68), οθόνη uaegfx 1280x720. Με το JIT οι απόλυτοι χρόνοι δεν ταιριάζουν με
πραγματικό Amiga, άρα μετράνε οι διαφορές ανάμεσα στα συστήματα.

Τα συστήματα:
- καθαρό 3.2
- καθαρό 3.9 από το CD, χωρίς Boing Bags
- CaffeineOS, που είναι 3.9 με δικό του ROM (45.57)

Σε καθένα μετρήθηκε η δική του επιφάνεια και το Zorro ως επιφάνεια. Στο
CaffeineOS μετρήθηκε και το Magellan.

Τα scripts είναι στο `tools/bench/os`. Έγιναν 5 εκκινήσεις και 5 αντιγραφές ανά
σύστημα, και κρατήθηκε η διάμεσος. Οι επαναλήψεις διαφέρουν περίπου ±0,1 s. Ο
υπολογιστής ήταν ήσυχος, με load < 4.

### Εκκίνηση (δευτερόλεπτα από το άνοιγμα)

«Έτοιμο» σημαίνει ότι η επιφάνεια απαντά στο ARexx. Στο Zorro σημαίνει επίσης
ότι το `BUSY` έχει γίνει 0. «Ηρεμεί» σημαίνει ότι η οθόνη σταματά να αλλάζει.

| Σύστημα | Έτοιμο | Ηρεμεί |
|---|---|---|
| CaffeineOS + Workbench | 3,25 | 4,2 |
| CaffeineOS + Magellan | 3,30 | 4,7 |
| CaffeineOS + Zorro | 3,51 | 4,9 |
| 3.2 + Workbench | 3,89 | 4,3 |
| 3.2 + Zorro | 3,97 | 6,7 |
| 3.9 + Workbench | 6,46 | 6,5 |
| 3.9 + Zorro | 7,41 | 9,9 |

- **Κοινό ξεκίνημα:** Όλα θέλουν περίπου 2,0 s μέχρι την πρώτη γραμμή του
  Startup-Sequence.
- **Επανεκκίνηση για το ROM:** Με ROM 3.1, το 3.2 και το 3.9 ξαναξεκινούν μία
  φορά για να φορτώσουν την ενημέρωση του ROM.
  - Στο 3.2 αυτό κοστίζει 0,5 s (`LoadModule`). Με πραγματικό ROM 3.2 δεν
    γίνεται καθόλου.
  - Στο 3.9 κοστίζει 3,6 s (`AmigaOS ROM Update`).
  - Το CaffeineOS δεν ξαναξεκινά, γιατί οι ενημερώσεις είναι μέσα στο ROM του.
- **Zorro:** Απαντά 0,1 s μετά το Workbench στο 3.2, 1 s στο 3.9 και 0,3 s στο
  CaffeineOS. Συνεχίζει να σχεδιάζει την επιφάνεια για 1,4–2,8 s ακόμη.

### Αντιγραφή από Work: σε RAM: (δευτερόλεπτα)

- **Πηγή και προορισμός:** Το Work: είναι φάκελος του υπολογιστή μέσω του
  FS-UAE, ο ίδιος για όλα τα συστήματα. Το Workbench στον ίδιο δίσκο μετακινεί
  αντί να αντιγράφει, γι' αυτό ο προορισμός είναι η RAM:.
- **Πώς ξεκινά η αντιγραφή:**
  - Workbench: σύρσιμο με το ποντίκι.
  - Zorro: `CMD COPYOTHER`.
  - Magellan: `Copy` μέσω ARexx.
- **Σταθερό κόστος:** Έχει αφαιρεθεί από τις τιμές. Είναι 0,40 s για το
  σύρσιμο του Workbench και 0,02–0,08 s για την εντολή ARexx.

| Σύστημα | 10.000 αρχεία, 10 MB (10 φάκελοι) | 1.800 αρχεία, 77 MB (60 φάκελοι) | 1 αρχείο 64 MB |
|---|---|---|---|
| 3.2 C:Copy | 2,68 | 0,38 | 0,10 |
| 3.2 Workbench | 5,16 | 0,60 | 0,18 |
| 3.2 Zorro | 3,39 | 0,38 | 0,08 |
| 3.9 C:Copy | 2,36 | 0,42 | 0,12 |
| 3.9 Workbench | 4,48 | 0,58 | 0,14 |
| 3.9 Zorro | 2,95 | 0,44 | 0,10 |
| CaffeineOS C:Copy | 4,90 | 0,86 | 0,16 |
| CaffeineOS Workbench | 2,97 | 0,68 | 0,22 |
| CaffeineOS Magellan | 3,64 | 0,80 | 0,18 |
| CaffeineOS Zorro | 4,32 | 0,68 | 0,14 |

- **3.2 και 3.9, πολλά μικρά αρχεία:** Το Zorro είναι 34 % πιο γρήγορο από το
  Workbench και στο 3.2 και στο 3.9. Είναι 25 % πιο αργό από το C:Copy, που
  δεν δείχνει τίποτα στην οθόνη.
- **3.2 και 3.9, φάκελοι με υποφακέλους:** Το Zorro είναι ίσο με το C:Copy.
- **Μεγάλο αρχείο:** Όλοι είναι ίσοι, γιατί μετράει μόνο ο δίσκος.
- **CaffeineOS:** Το Workbench του είναι το πιο γρήγορο στα μικρά αρχεία. Το
  C:Copy και το Zorro είναι πιο αργά εκεί απ' ό,τι στα άλλα συστήματα. Η αιτία
  είναι το AutoUpdateWB (δες παρακάτω).

### Γιατί το CaffeineOS αντιγράφει πιο αργά: AutoUpdateWB

Όταν η επιφάνεια είναι το Workbench, το `SYS:WBStartup/Finish` του CaffeineOS
ξεκινά το `SYS:WBStartup/Disabled/AutoUpdateWB`. Αυτό αλλάζει (patch) το DOS,
ώστε τα παράθυρα του Workbench να ενημερώνονται όταν αλλάζουν αρχεία. Έτσι, για
κάθε πρόγραμμα εκτός από το ίδιο το Workbench:
- η δημιουργία αρχείου θέλει περίπου διπλάσιο χρόνο
- η διαγραφή θέλει 3–4 φορές περισσότερο

Με το Magellan (`WBENV` dopus) το AutoUpdateWB δεν ξεκινά.

Βρέθηκε με αντίγραφα του CaffeineOS που έτρεχαν μαζί, το καθένα με κάτι
αφαιρεμένο. Σε κάθε αντίγραφο μετρήθηκε η δημιουργία, η διαγραφή, το Lock και
το SetFileDate 1.000 φορές στη RAM:. Δεν έκαναν καμία διαφορά:
- ο χειριστής της RAM: (ram 44.24)
- τα SaferPatches, TrueMultiAssigns, StackAttack, TagLife, CopyMemAIO
- το MCP και τα άλλα προγράμματα του WBStartup
- τα υπόλοιπα προγράμματα του `Finish`

Αντιγραφή 10.000 αρχείων από Work: σε RAM:. Έτρεξαν 4 μηχανές μαζί με φορτίο
περίπου 8, άρα μετράει η σύγκριση και όχι οι απόλυτοι χρόνοι:

| CaffeineOS | με AutoUpdateWB | χωρίς |
|---|---|---|
| Zorro | 4,6 | 3,6 |
| C:Copy | 5,9 | 4,3 |
| Workbench | 3,8 | 3,8 |

Χωρίς το AutoUpdateWB, το Zorro φτάνει το Workbench. Για να το σβήσεις, βάζεις
`;` μπροστά από τη γραμμή του στο `SYS:WBStartup/Finish`. Τότε τα παράθυρα του
Workbench δεν ανανεώνονται μόνα τους όταν άλλο πρόγραμμα αλλάζει αρχεία. Τα
παράθυρα του Zorro ανανεώνονται κανονικά με το notify του DOS.

### English: boot and copy speed, AmigaOS 3.2, 3.9 and CaffeineOS with Zorro 1.81 (1 Jan 2027)

All systems ran on the same FS-UAE machine: an A4000 with a 68040 and JIT,
Kickstart ROM 3.1 (40.68), and a uaegfx screen at 1280x720. With JIT the
absolute times are not those of a real Amiga, so compare the systems with each
other.

The systems:
- clean 3.2
- clean 3.9 from the CD, without Boing Bags
- CaffeineOS, which is 3.9 with its own ROM (45.57)

Each system was measured with its own desktop and with Zorro as the desktop.
CaffeineOS was also measured with Magellan.

The scripts are in `tools/bench/os`. Each value is the median of 5 boots or
5 copies. Runs differ by about ±0.1 s. The host was idle (load < 4).

**Boot, in seconds from power on.** "Ready" means the desktop answers ARexx;
for Zorro, it also means `BUSY` has returned 0. "Settled" means the screen
stops changing.

| System | Ready | Settled |
|---|---|---|
| CaffeineOS + Workbench | 3.25 | 4.2 |
| CaffeineOS + Magellan | 3.30 | 4.7 |
| CaffeineOS + Zorro | 3.51 | 4.9 |
| 3.2 + Workbench | 3.89 | 4.3 |
| 3.2 + Zorro | 3.97 | 6.7 |
| 3.9 + Workbench | 6.46 | 6.5 |
| 3.9 + Zorro | 7.41 | 9.9 |

- **Common start:** every system takes about 2.0 s to reach the first line of
  the Startup-Sequence.
- **ROM update reboot:** on a 3.1 ROM, 3.2 and 3.9 reboot once to load the ROM
  update.
  - On 3.2 this costs 0.5 s (`LoadModule`). With a real 3.2 ROM it does not
    happen at all.
  - On 3.9 it costs 3.6 s (`AmigaOS ROM Update`).
  - CaffeineOS does not reboot, because the updates are in its ROM.
- **Zorro:** it is ready 0.1 s after Workbench on 3.2, 1 s after on 3.9 and
  0.3 s after on CaffeineOS. It then keeps drawing its desktop for another
  1.4–2.8 s.

**Copy from Work: to RAM:, in seconds.**
- **Source and destination:** Work: is a host folder through FS-UAE, the same
  for every system. On the same volume Workbench moves files instead of copying
  them, so the destination is RAM:.
- **How each copy starts:**
  - Workbench: an icon drag.
  - Zorro: `CMD COPYOTHER`.
  - Magellan: `Copy` over ARexx.
- **Fixed overhead:** subtracted from the values. It is 0.40 s for the
  Workbench drag and 0.02–0.08 s for the ARexx commands.

| System | 10,000 files, 10 MB (10 drawers) | 1,800 files, 77 MB (60 drawers) | 1 file, 64 MB |
|---|---|---|---|
| 3.2 C:Copy | 2.68 | 0.38 | 0.10 |
| 3.2 Workbench | 5.16 | 0.60 | 0.18 |
| 3.2 Zorro | 3.39 | 0.38 | 0.08 |
| 3.9 C:Copy | 2.36 | 0.42 | 0.12 |
| 3.9 Workbench | 4.48 | 0.58 | 0.14 |
| 3.9 Zorro | 2.95 | 0.44 | 0.10 |
| CaffeineOS C:Copy | 4.90 | 0.86 | 0.16 |
| CaffeineOS Workbench | 2.97 | 0.68 | 0.22 |
| CaffeineOS Magellan | 3.64 | 0.80 | 0.18 |
| CaffeineOS Zorro | 4.32 | 0.68 | 0.14 |

- **3.2 and 3.9, many small files:** Zorro is 34 % faster than Workbench on
  both 3.2 and 3.9. It is 25 % slower than C:Copy, which shows
  nothing on screen.
- **3.2 and 3.9, drawers with subdrawers:** Zorro matches C:Copy.
- **One large file:** all are equal, because only the disk counts.
- **CaffeineOS:** its Workbench is the fastest with small files. C:Copy and
  Zorro are slower there than on the other systems. The cause is AutoUpdateWB
  (see below).

**Why CaffeineOS copies more slowly: AutoUpdateWB.** When the desktop is
Workbench, CaffeineOS's `SYS:WBStartup/Finish` starts
`SYS:WBStartup/Disabled/AutoUpdateWB`. It patches DOS so that Workbench windows
update when files change. As a result, for every program except Workbench
itself:
- creating a file takes about twice as long
- deleting a file takes 3–4 times as long

With Magellan (`WBENV` dopus) AutoUpdateWB is not started.

This was found by running CaffeineOS copies side by side, each with one thing
removed. On each copy, file create, delete, Lock and SetFileDate were timed
1,000 times in RAM:. None of these made any difference:
- the RAM: handler (ram 44.24)
- SaferPatches, TrueMultiAssigns, StackAttack, TagLife and CopyMemAIO
- MCP and the other WBStartup programs
- the other programs started by `Finish`

Copying 10,000 files from Work: to RAM:, with 4 machines side by side at a load
of about 8, so compare the rows with each other rather than reading the
absolute times:

| CaffeineOS | with AutoUpdateWB | without |
|---|---|---|
| Zorro | 4.6 | 3.6 |
| C:Copy | 5.9 | 4.3 |
| Workbench | 3.8 | 3.8 |

Without AutoUpdateWB, Zorro matches Workbench. To turn it off, put `;` in front
of its line in `SYS:WBStartup/Finish`. Workbench windows then no longer refresh
by themselves when another program changes files. Zorro's windows still refresh
through DOS notification.
