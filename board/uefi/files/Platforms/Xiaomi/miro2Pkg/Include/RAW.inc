# miroPkg: the vendor DXE set is shared across SM8750 boards, so it is taken
# from Binaries/dada (the same tree is aliased as Binaries/dodge upstream).
# Copy or symlink it to Binaries/miro if a private set is ever needed.
  FILE FREEFORM = A1E235DE-E825-4591-9623-C43175811826 {
    SECTION UI = "SecParti.cfg"
    SECTION RAW = Binaries/dada/RawFiles/SecParti.cfg
  }

  FILE FREEFORM = 21E9BDD9-6C3F-4F10-84A5-BBEC322741F1 {
    SECTION UI = "uefipil.cfg"
    SECTION RAW = Binaries/dada/RawFiles/uefipil.cfg
  }
