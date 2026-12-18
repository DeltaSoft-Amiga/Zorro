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
