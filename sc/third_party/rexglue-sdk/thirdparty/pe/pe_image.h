 

/* Copyright (c) Microsoft Corporation. All rights reserved. */
 

#ifndef UNALIGNED
 
#define UNALIGNED
#endif

#ifdef _MSC_VER
#pragma pack (1)
#endif

 
#ifdef IMAGE_NT_SIGNATURE
#define IMAGE_SIZEOF_NT_OPTIONAL_HEADER      224
#define IMAGE_FILE_MACHINE_POWERPCBE         0x01F2   
#endif

 


#ifndef IMAGE_NT_SIGNATURE

#define IMAGE_DOS_SIGNATURE                 0x5A4D       
#define IMAGE_OS2_SIGNATURE                 0x454E       
#define IMAGE_OS2_SIGNATURE_LE              0x454C       
#define IMAGE_NT_SIGNATURE                  0x00004550   

typedef struct _IMAGE_DOS_HEADER {       
    uint16_t   e_magic;                      
    uint16_t   e_cblp;                       
    uint16_t   e_cp;                         
    uint16_t   e_crlc;                       
    uint16_t   e_cparhdr;                    
    uint16_t   e_minalloc;                   
    uint16_t   e_maxalloc;                   
    uint16_t   e_ss;                         
    uint16_t   e_sp;                         
    uint16_t   e_csum;                       
    uint16_t   e_ip;                         
    uint16_t   e_cs;                         
    uint16_t   e_lfarlc;                     
    uint16_t   e_ovno;                       
    uint16_t   e_res[4];                     
    uint16_t   e_oemid;                      
    uint16_t   e_oeminfo;                    
    uint16_t   e_res2[10];                   
    int32_t   e_lfanew;                     
  } IMAGE_DOS_HEADER, *PIMAGE_DOS_HEADER;

typedef struct _IMAGE_OS2_HEADER {       
    uint16_t   ne_magic;                     
    int8_t    ne_ver;                       
    int8_t    ne_rev;                       
    uint16_t   ne_enttab;                    
    uint16_t   ne_cbenttab;                  
    int32_t   ne_crc;                       
    uint16_t   ne_flags;                     
    uint16_t   ne_autodata;                  
    uint16_t   ne_heap;                      
    uint16_t   ne_stack;                     
    int32_t   ne_csip;                      
    int32_t   ne_sssp;                      
    uint16_t   ne_cseg;                      
    uint16_t   ne_cmod;                      
    uint16_t   ne_cbnrestab;                 
    uint16_t   ne_segtab;                    
    uint16_t   ne_rsrctab;                   
    uint16_t   ne_restab;                    
    uint16_t   ne_modtab;                    
    uint16_t   ne_imptab;                    
    int32_t   ne_nrestab;                   
    uint16_t   ne_cmovent;                   
    uint16_t   ne_align;                     
    uint16_t   ne_cres;                      
    uint8_t   ne_exetyp;                    
    uint8_t   ne_flagsothers;               
    uint16_t   ne_pretthunks;                
    uint16_t   ne_psegrefbytes;              
    uint16_t   ne_swaparea;                  
    uint16_t   ne_expver;                    
  } IMAGE_OS2_HEADER, *PIMAGE_OS2_HEADER;

 



typedef struct _IMAGE_FILE_HEADER {
    uint16_t    Machine;
    uint16_t    NumberOfSections;
    uint32_t   TimeDateStamp;
    uint32_t   PointerToSymbolTable;
    uint32_t   NumberOfSymbols;
    uint16_t    SizeOfOptionalHeader;
    uint16_t    Characteristics;
} IMAGE_FILE_HEADER, *PIMAGE_FILE_HEADER;

#define IMAGE_SIZEOF_FILE_HEADER             20

#define IMAGE_FILE_RELOCS_STRIPPED           0x0001   
#define IMAGE_FILE_EXECUTABLE_IMAGE          0x0002   
#define IMAGE_FILE_LINE_NUMS_STRIPPED        0x0004   
#define IMAGE_FILE_LOCAL_SYMS_STRIPPED       0x0008   
#define IMAGE_FILE_MINIMAL_OBJECT            0x0010   
#define IMAGE_FILE_UPDATE_OBJECT             0x0020   
#define IMAGE_FILE_16BIT_MACHINE             0x0040   
#define IMAGE_FILE_BYTES_REVERSED_LO         0x0080   
#define IMAGE_FILE_32BIT_MACHINE             0x0100   
#define IMAGE_FILE_DEBUG_STRIPPED            0x0200   
#define IMAGE_FILE_PATCH                     0x0400   
#define IMAGE_FILE_SYSTEM                    0x1000   
#define IMAGE_FILE_DLL                       0x2000   
#define IMAGE_FILE_BYTES_REVERSED_HI         0x8000   

#define IMAGE_FILE_MACHINE_UNKNOWN           0
#define IMAGE_FILE_MACHINE_I860              0x14d    
#define IMAGE_FILE_MACHINE_I386              0x14c    
#define IMAGE_FILE_MACHINE_R3000             0x162    
#define IMAGE_FILE_MACHINE_R4000             0x166    
#define IMAGE_FILE_MACHINE_R10000            0x0168   
#define IMAGE_FILE_MACHINE_ALPHA             0x184    
#define IMAGE_FILE_MACHINE_POWERPC           0x01F0   
#define IMAGE_FILE_MACHINE_POWERPCBE         0x01F2   
#define IMAGE_FILE_MACHINE_SH3               0x01a2   
#define IMAGE_FILE_MACHINE_SH3E              0x01a4   
#define IMAGE_FILE_MACHINE_SH4               0x01a6   
#define IMAGE_FILE_MACHINE_ARM               0x01c0   
#define IMAGE_FILE_MACHINE_THUMB             0x01c2
#define IMAGE_FILE_MACHINE_IA64              0x0200   
#define IMAGE_FILE_MACHINE_MIPS16            0x0266   
#define IMAGE_FILE_MACHINE_MIPSFPU           0x0366   
#define IMAGE_FILE_MACHINE_MIPSFPU16         0x0466   
#define IMAGE_FILE_MACHINE_ALPHA64           0x0284   
#define IMAGE_FILE_MACHINE_AXP64             IMAGE_FILE_MACHINE_ALPHA64
#define IMAGE_FILE_MACHINE_CEF               0xC0EF

 



typedef struct _IMAGE_DATA_DIRECTORY {
    uint32_t   VirtualAddress;
    uint32_t   Size;
} IMAGE_DATA_DIRECTORY, *PIMAGE_DATA_DIRECTORY;

#define IMAGE_NUMBEROF_DIRECTORY_ENTRIES    16

 



typedef struct _IMAGE_OPTIONAL_HEADER {
     



    uint16_t    Magic;
    uint8_t    MajorLinkerVersion;
    uint8_t    MinorLinkerVersion;
    uint32_t   SizeOfCode;
    uint32_t   SizeOfInitializedData;
    uint32_t   SizeOfUninitializedData;
    uint32_t   AddressOfEntryPoint;
    uint32_t   BaseOfCode;
    uint32_t   BaseOfData;

     



    uint32_t   ImageBase;
    uint32_t   SectionAlignment;
    uint32_t   FileAlignment;
    uint16_t    MajorOperatingSystemVersion;
    uint16_t    MinorOperatingSystemVersion;
    uint16_t    MajorImageVersion;
    uint16_t    MinorImageVersion;
    uint16_t    MajorSubsystemVersion;
    uint16_t    MinorSubsystemVersion;
    uint32_t   Reserved1;
    uint32_t   SizeOfImage;
    uint32_t   SizeOfHeaders;
    uint32_t   CheckSum;
    uint16_t    Subsystem;
    uint16_t    DllCharacteristics;
    uint32_t   SizeOfStackReserve;
    uint32_t   SizeOfStackCommit;
    uint32_t   SizeOfHeapReserve;
    uint32_t   SizeOfHeapCommit;
    uint32_t   LoaderFlags;
    uint32_t   NumberOfRvaAndSizes;
    IMAGE_DATA_DIRECTORY DataDirectory[IMAGE_NUMBEROF_DIRECTORY_ENTRIES];
} IMAGE_OPTIONAL_HEADER, *PIMAGE_OPTIONAL_HEADER;

typedef IMAGE_OPTIONAL_HEADER IMAGE_OPTIONAL_HEADER32;

#define IMAGE_SIZEOF_STD_OPTIONAL_HEADER      28
#define IMAGE_SIZEOF_NT_OPTIONAL_HEADER      224

#define IMAGE_NT_OPTIONAL_HDR32_MAGIC       0x10b

#ifdef _WIN64
#define IMAGE_NT_OPTIONAL_HDR_MAGIC         IMAGE_NT_OPTIONAL_HDR64_MAGIC
#else
#define IMAGE_NT_OPTIONAL_HDR_MAGIC         IMAGE_NT_OPTIONAL_HDR32_MAGIC
#endif

typedef struct _IMAGE_NT_HEADERS {
    uint32_t Signature;
    IMAGE_FILE_HEADER FileHeader;
    IMAGE_OPTIONAL_HEADER OptionalHeader;
} IMAGE_NT_HEADERS, *PIMAGE_NT_HEADERS;

typedef IMAGE_NT_HEADERS IMAGE_NT_HEADERS32;

#define IMAGE_FIRST_SECTION( ntheader ) ((PIMAGE_SECTION_HEADER)        \
    ((uint8_t*)ntheader +                                               \
     offsetof( IMAGE_NT_HEADERS, OptionalHeader ) +                     \
     ((PIMAGE_NT_HEADERS)(ntheader))->FileHeader.SizeOfOptionalHeader   \
    ))


 

#define IMAGE_SUBSYSTEM_UNKNOWN              0    
#define IMAGE_SUBSYSTEM_NATIVE               1    
#define IMAGE_SUBSYSTEM_WINDOWS_GUI          2    
#define IMAGE_SUBSYSTEM_WINDOWS_CUI          3    
#define IMAGE_SUBSYSTEM_OS2_CUI              5    
#define IMAGE_SUBSYSTEM_POSIX_CUI            7    
#define IMAGE_SUBSYSTEM_XBOX                14

 

#define IMAGE_LIBRARY_PROCESS_INIT           1    
#define IMAGE_LIBRARY_PROCESS_TERM           2    
#define IMAGE_LIBRARY_THREAD_INIT            4    
#define IMAGE_LIBRARY_THREAD_TERM            8    

 



#define IMAGE_LOADER_FLAGS_BREAK_ON_LOAD    0x00000001
#define IMAGE_LOADER_FLAGS_DEBUG_ON_LOAD    0x00000002


 

#define IMAGE_DIRECTORY_ENTRY_EXPORT         0    
#define IMAGE_DIRECTORY_ENTRY_IMPORT         1    
#define IMAGE_DIRECTORY_ENTRY_RESOURCE       2    
#define IMAGE_DIRECTORY_ENTRY_EXCEPTION      3    
#define IMAGE_DIRECTORY_ENTRY_SECURITY       4    
#define IMAGE_DIRECTORY_ENTRY_BASERELOC      5    
#define IMAGE_DIRECTORY_ENTRY_DEBUG          6    
#define IMAGE_DIRECTORY_ENTRY_COPYRIGHT      7    
#define IMAGE_DIRECTORY_ENTRY_GLOBALPTR      8    
#define IMAGE_DIRECTORY_ENTRY_TLS            9    
#define IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG   10    

#ifdef USES_COMPLUS20
#define IMAGE_DIRECTORY_ENTRY_COMHEADER     14    
#endif


 



#define IMAGE_SIZEOF_SHORT_NAME              8

typedef struct _IMAGE_SECTION_HEADER {
    uint8_t    Name[IMAGE_SIZEOF_SHORT_NAME];
    union {
            uint32_t   PhysicalAddress;
            uint32_t   VirtualSize;
    } Misc;
    uint32_t   VirtualAddress;
    uint32_t   SizeOfRawData;
    uint32_t   PointerToRawData;
    uint32_t   PointerToRelocations;
    uint32_t   PointerToLinenumbers;
    uint16_t    NumberOfRelocations;
    uint16_t    NumberOfLinenumbers;
    uint32_t   Characteristics;
} IMAGE_SECTION_HEADER, *PIMAGE_SECTION_HEADER;

#define IMAGE_SIZEOF_SECTION_HEADER          40

#define IMAGE_SCN_TYPE_REGULAR               0x00000000   

#define IMAGE_SCN_TYPE_NO_LOAD               0x00000002   
#define IMAGE_SCN_TYPE_GROUPED               0x00000004   
#define IMAGE_SCN_TYPE_NO_PAD                0x00000008   
#define IMAGE_SCN_TYPE_COPY                  0x00000010   

#define IMAGE_SCN_CNT_CODE                   0x00000020   
#define IMAGE_SCN_CNT_INITIALIZED_DATA       0x00000040   
#define IMAGE_SCN_CNT_UNINITIALIZED_DATA     0x00000080   

#define IMAGE_SCN_LNK_OTHER                  0x00000100   
#define IMAGE_SCN_LNK_INFO                   0x00000200   
#define IMAGE_SCN_LNK_OVERLAY                0x00000400   
#define IMAGE_SCN_LNK_REMOVE                 0x00000800   
#define IMAGE_SCN_LNK_COMDAT                 0x00001000   

#define IMAGE_SCN_ALIGN_1BYTES               0x00100000
#define IMAGE_SCN_ALIGN_2BYTES               0x00200000
#define IMAGE_SCN_ALIGN_4BYTES               0x00300000
#define IMAGE_SCN_ALIGN_8BYTES               0x00400000
#define IMAGE_SCN_ALIGN_16BYTES              0x00500000   
#define IMAGE_SCN_ALIGN_32BYTES              0x00600000
#define IMAGE_SCN_ALIGN_64BYTES              0x00700000

#define IMAGE_SCN_MEM_DISCARDABLE            0x02000000   
#define IMAGE_SCN_MEM_NOT_CACHED             0x04000000   
#define IMAGE_SCN_MEM_NOT_PAGED              0x08000000   
#define IMAGE_SCN_MEM_SHARED                 0x10000000   
#define IMAGE_SCN_MEM_EXECUTE                0x20000000   
#define IMAGE_SCN_MEM_READ                   0x40000000   
#define IMAGE_SCN_MEM_WRITE                  0x80000000   

 



typedef struct _IMAGE_SYMBOL {
    union {
        uint8_t    ShortName[8];
        struct {
            uint32_t   Short;      
            uint32_t   Long;       
        } Name;
        uint8_t*   LongName[2];
    } N;
    uint32_t    Value;
    int16_t     SectionNumber;
    uint16_t    Type;
    uint8_t     StorageClass;
    uint8_t     NumberOfAuxSymbols;
} IMAGE_SYMBOL;
typedef IMAGE_SYMBOL UNALIGNED *PIMAGE_SYMBOL;

#define IMAGE_SIZEOF_SYMBOL                  18

 






#define IMAGE_SYM_UNDEFINED           (int16 )0            
#define IMAGE_SYM_ABSOLUTE            (int16 )-1           
#define IMAGE_SYM_DEBUG               (int16 )-2           

 



#define IMAGE_SYM_TYPE_NULL                  0            
#define IMAGE_SYM_TYPE_VOID                  1
#define IMAGE_SYM_TYPE_CHAR                  2            
#define IMAGE_SYM_TYPE_SHORT                 3            
#define IMAGE_SYM_TYPE_INT                   4
#define IMAGE_SYM_TYPE_LONG                  5
#define IMAGE_SYM_TYPE_FLOAT                 6
#define IMAGE_SYM_TYPE_DOUBLE                7
#define IMAGE_SYM_TYPE_STRUCT                8
#define IMAGE_SYM_TYPE_UNION                 9
#define IMAGE_SYM_TYPE_ENUM                  10           
#define IMAGE_SYM_TYPE_MOE                   11           
#define IMAGE_SYM_TYPE_UCHAR                 12
#define IMAGE_SYM_TYPE_USHORT                13
#define IMAGE_SYM_TYPE_UINT                  14
#define IMAGE_SYM_TYPE_ULONG                 15

 



#define IMAGE_SYM_DTYPE_NULL                 0            
#define IMAGE_SYM_DTYPE_POINTER              1            
#define IMAGE_SYM_DTYPE_FUNCTION             2            
#define IMAGE_SYM_DTYPE_ARRAY                3            

 



#define IMAGE_SYM_CLASS_END_OF_FUNCTION      (uint8_t )-1
#define IMAGE_SYM_CLASS_NULL                 0
#define IMAGE_SYM_CLASS_AUTOMATIC            1
#define IMAGE_SYM_CLASS_EXTERNAL             2
#define IMAGE_SYM_CLASS_STATIC               3
#define IMAGE_SYM_CLASS_REGISTER             4
#define IMAGE_SYM_CLASS_EXTERNAL_DEF         5
#define IMAGE_SYM_CLASS_LABEL                6
#define IMAGE_SYM_CLASS_UNDEFINED_LABEL      7
#define IMAGE_SYM_CLASS_MEMBER_OF_STRUCT     8
#define IMAGE_SYM_CLASS_ARGUMENT             9
#define IMAGE_SYM_CLASS_STRUCT_TAG           10
#define IMAGE_SYM_CLASS_MEMBER_OF_UNION      11
#define IMAGE_SYM_CLASS_UNION_TAG            12
#define IMAGE_SYM_CLASS_TYPE_DEFINITION      13
#define IMAGE_SYM_CLASS_UNDEFINED_STATIC     14
#define IMAGE_SYM_CLASS_ENUM_TAG             15
#define IMAGE_SYM_CLASS_MEMBER_OF_ENUM       16
#define IMAGE_SYM_CLASS_REGISTER_PARAM       17
#define IMAGE_SYM_CLASS_BIT_FIELD            18
#define IMAGE_SYM_CLASS_BLOCK                100
#define IMAGE_SYM_CLASS_FUNCTION             101
#define IMAGE_SYM_CLASS_END_OF_STRUCT        102
#define IMAGE_SYM_CLASS_FILE                 103
#define IMAGE_SYM_CLASS_SECTION              104
#define IMAGE_SYM_CLASS_WEAK_EXTERNAL        105

 

#define N_BTMASK                            017
#define N_TMASK                             060
#define N_TMASK1                            0300
#define N_TMASK2                            0360
#define N_BTSHFT                            4
#define N_TSHIFT                            2

 

 
#define BTYPE(x) ((x) & N_BTMASK)

 
#ifndef ISPTR
#define ISPTR(x) (((x) & N_TMASK) == (IMAGE_SYM_DTYPE_POINTER << N_BTSHFT))
#endif

 
#ifndef ISFCN
#define ISFCN(x) (((x) & N_TMASK) == (IMAGE_SYM_DTYPE_FUNCTION << N_BTSHFT))
#endif

 

#ifndef ISARY
#define ISARY(x) (((x) & N_TMASK) == (IMAGE_SYM_DTYPE_ARRAY << N_BTSHFT))
#endif

 
#ifndef ISTAG
#define ISTAG(x) ((x)==IMAGE_SYM_CLASS_STRUCT_TAG || (x)==IMAGE_SYM_CLASS_UNION_TAG || (x)==IMAGE_SYM_CLASS_ENUM_TAG)
#endif

#ifndef INCREF
#define INCREF(x) ((((x)&~N_BTMASK)<<N_TSHIFT)|(IMAGE_SYM_DTYPE_POINTER<<N_BTSHFT)|((x)&N_BTMASK))
#endif
#ifndef DECREF
#define DECREF(x) ((((x)>>N_TSHIFT)&~N_BTMASK)|((x)&N_BTMASK))
#endif

 



typedef union _IMAGE_AUX_SYMBOL {
    struct {
        uint32_t    TagIndex;                       
        union {
            struct {
                uint16_t    Linenumber;              
                uint16_t    Size;                    
            } LnSz;
           uint32_t    TotalSize;
        } Misc;
        union {
            struct {                             
                uint32_t    PointerToLinenumber;
                uint32_t    PointerToNextFunction;
            } Function;
            struct {                             
                uint16_t     Dimension[4];
            } Array;
        } FcnAry;
        uint16_t    TvIndex;                         
    } Sym;
    struct {
        uint8_t    Name[IMAGE_SIZEOF_SYMBOL];
    } File;
    struct {
        uint32_t   Length;                          
        uint16_t    NumberOfRelocations;             
        uint16_t    NumberOfLinenumbers;             
        uint32_t   CheckSum;                        
        int16_t    Number;                          
        uint8_t    Selection;                       
    } Section;
} IMAGE_AUX_SYMBOL;
typedef IMAGE_AUX_SYMBOL UNALIGNED *PIMAGE_AUX_SYMBOL;

#define IMAGE_SIZEOF_AUX_SYMBOL              18

 



#define IMAGE_COMDAT_SELECT_UNKNOWN        0
#define IMAGE_COMDAT_SELECT_NODUPLICATES   1
#define IMAGE_COMDAT_SELECT_ANY            2
#define IMAGE_COMDAT_SELECT_SAME_SIZE      3
#define IMAGE_COMDAT_SELECT_EXACT_MATCH    4
#define IMAGE_COMDAT_SELECT_ASSOCIATIVE    5

#define IMAGE_WEAK_EXTERN_SEARCH_UNKNOWN   0
#define IMAGE_WEAK_EXTERN_SEARCH_NOLIBRARY 1
#define IMAGE_WEAK_EXTERN_SEARCH_LIBRARY   2


 



typedef struct _IMAGE_RELOCATION {
    uint32_t   VirtualAddress;
    uint32_t   SymbolTableIndex;
    uint16_t    Type;
} IMAGE_RELOCATION;
typedef IMAGE_RELOCATION UNALIGNED *PIMAGE_RELOCATION;

#define IMAGE_SIZEOF_RELOCATION              10

 



#define IMAGE_REL_I860_ABSOLUTE              0            
#define IMAGE_REL_I860_DIR32                 06           
#define IMAGE_REL_I860_DIR32NB               07
#define IMAGE_REL_I860_SECTION               012
#define IMAGE_REL_I860_SECREL                013
#define IMAGE_REL_I860_PAIR                  034
#define IMAGE_REL_I860_HIGH                  036
#define IMAGE_REL_I860_LOW0                  037
#define IMAGE_REL_I860_LOW1                  040
#define IMAGE_REL_I860_LOW2                  041
#define IMAGE_REL_I860_LOW3                  042
#define IMAGE_REL_I860_LOW4                  043
#define IMAGE_REL_I860_SPLIT0                044
#define IMAGE_REL_I860_SPLIT1                045
#define IMAGE_REL_I860_SPLIT2                046
#define IMAGE_REL_I860_HIGHADJ               047
#define IMAGE_REL_I860_BRADDR                050

 



#define IMAGE_REL_I386_ABSOLUTE              0            
#define IMAGE_REL_I386_DIR16                 01           
#define IMAGE_REL_I386_REL16                 02           
#define IMAGE_REL_I386_DIR32                 06           
#define IMAGE_REL_I386_DIR32NB               07           
#define IMAGE_REL_I386_SEG12                 011          
#define IMAGE_REL_I386_SECTION               012
#define IMAGE_REL_I386_SECREL                013
#define IMAGE_REL_I386_REL32                 024          

 



#define IMAGE_REL_MIPS_ABSOLUTE              0            
#define IMAGE_REL_MIPS_REFHALF               01
#define IMAGE_REL_MIPS_REFWORD               02
#define IMAGE_REL_MIPS_JMPADDR               03
#define IMAGE_REL_MIPS_REFHI                 04
#define IMAGE_REL_MIPS_REFLO                 05
#define IMAGE_REL_MIPS_GPREL                 06
#define IMAGE_REL_MIPS_LITERAL               07
#define IMAGE_REL_MIPS_SECTION               012
#define IMAGE_REL_MIPS_SECREL                013
#define IMAGE_REL_MIPS_REFWORDNB             042
#define IMAGE_REL_MIPS_PAIR                  045

 



#define IMAGE_REL_ALPHA_ABSOLUTE             0x0
#define IMAGE_REL_ALPHA_REFLONG              0x1
#define IMAGE_REL_ALPHA_REFQUAD              0x2
#define IMAGE_REL_ALPHA_GPREL32              0x3
#define IMAGE_REL_ALPHA_LITERAL              0x4
#define IMAGE_REL_ALPHA_LITUSE               0x5
#define IMAGE_REL_ALPHA_GPDISP               0x6
#define IMAGE_REL_ALPHA_BRADDR               0x7
#define IMAGE_REL_ALPHA_HINT                 0x8
#define IMAGE_REL_ALPHA_INLINE_REFLONG       0x9
#define IMAGE_REL_ALPHA_REFHI                0xA
#define IMAGE_REL_ALPHA_REFLO                0xB
#define IMAGE_REL_ALPHA_PAIR                 0xC
#define IMAGE_REL_ALPHA_MATCH                0xD
#define IMAGE_REL_ALPHA_SECTION              0xE
#define IMAGE_REL_ALPHA_SECREL               0xF
#define IMAGE_REL_ALPHA_REFLONGNB            0x10

 



typedef struct _IMAGE_BASE_RELOCATION {
    uint32_t   VirtualAddress;
    uint32_t   SizeOfBlock;
 
} IMAGE_BASE_RELOCATION, *PIMAGE_BASE_RELOCATION;

#define IMAGE_SIZEOF_BASE_RELOCATION         8

 



#define IMAGE_REL_BASED_ABSOLUTE              0
#define IMAGE_REL_BASED_HIGH                  1
#define IMAGE_REL_BASED_LOW                   2
#define IMAGE_REL_BASED_HIGHLOW               3
#define IMAGE_REL_BASED_HIGHADJ               4
#define IMAGE_REL_BASED_MIPS_JMPADDR          5
#define IMAGE_REL_BASED_I860_BRADDR           6
#define IMAGE_REL_BASED_I860_SPLIT            7

 



typedef struct _IMAGE_LINENUMBER {
    union {
        uint32_t   SymbolTableIndex;                        
        uint32_t   VirtualAddress;                          
    } Type;
    uint16_t    Linenumber;                                  
} IMAGE_LINENUMBER;
typedef IMAGE_LINENUMBER UNALIGNED *PIMAGE_LINENUMBER;

#define IMAGE_SIZEOF_LINENUMBER              6

 



#define IMAGE_ARCHIVE_START_SIZE             8
#define IMAGE_ARCHIVE_START                  "!<arch>\n"
#define IMAGE_ARCHIVE_END                    "`\n"
#define IMAGE_ARCHIVE_PAD                    "\n"
#define IMAGE_ARCHIVE_LINKER_MEMBER          "/               "
#define IMAGE_ARCHIVE_LONGNAMES_MEMBER       "//              "

typedef struct _IMAGE_ARCHIVE_MEMBER_HEADER {
    uint8_t     Name[16];                                   
    uint8_t     Date[12];                                   
    uint8_t     UserID[6];                                  
    uint8_t     GroupID[6];                                 
    uint8_t     Mode[8];                                    
    uint8_t     Size[10];                                   
    uint8_t     EndHeader[2];                               
} IMAGE_ARCHIVE_MEMBER_HEADER, *PIMAGE_ARCHIVE_MEMBER_HEADER;

#define IMAGE_SIZEOF_ARCHIVE_MEMBER_HDR      60

 



 



typedef struct _IMAGE_EXPORT_DIRECTORY {
    uint32_t   Characteristics;
    uint32_t   TimeDateStamp;
    uint16_t   MajorVersion;
    uint16_t   MinorVersion;
    uint32_t   Name;
    uint32_t   Base;
    uint32_t   NumberOfFunctions;
    uint32_t   NumberOfNames;
    uint32_t   **AddressOfFunctions;
    uint32_t   **AddressOfNames;
    uint16_t   **AddressOfNameOrdinals;
} IMAGE_EXPORT_DIRECTORY, *PIMAGE_EXPORT_DIRECTORY;

 



typedef struct _IMAGE_IMPORT_BY_NAME {
    uint16_t    Hint;
    uint8_t    Name[1];
} IMAGE_IMPORT_BY_NAME, *PIMAGE_IMPORT_BY_NAME;

typedef struct _IMAGE_THUNK_DATA {
    union {
        uint32_t *Function;
        uint32_t Ordinal;
        PIMAGE_IMPORT_BY_NAME AddressOfData;
    } u1;
} IMAGE_THUNK_DATA, *PIMAGE_THUNK_DATA;

#define IMAGE_ORDINAL_FLAG 0x80000000
#define IMAGE_SNAP_BY_ORDINAL(Ordinal) ((Ordinal & IMAGE_ORDINAL_FLAG) != 0)
#define IMAGE_ORDINAL(Ordinal) (Ordinal & 0xffff)

typedef struct _IMAGE_IMPORT_DESCRIPTOR {
    uint32_t   Characteristics;
    uint32_t   TimeDateStamp;
    uint32_t   ForwarderChain;
    uint32_t   Name;
    PIMAGE_THUNK_DATA FirstThunk;
} IMAGE_IMPORT_DESCRIPTOR, *PIMAGE_IMPORT_DESCRIPTOR;

 



typedef void (*PIMAGE_TLS_CALLBACK) (
    void* DllHandle,
    uint32_t Reason,
    void* Reserved
    );

typedef struct _IMAGE_TLS_DIRECTORY {
    uint32_t   StartAddressOfRawData;
    uint32_t   EndAddressOfRawData;
    uint32_t   *AddressOfIndex;
    PIMAGE_TLS_CALLBACK *AddressOfCallBacks;
    uint32_t   SizeOfZeroFill;
    uint32_t   Characteristics;
} IMAGE_TLS_DIRECTORY, *PIMAGE_TLS_DIRECTORY;


 



 













typedef struct _IMAGE_RESOURCE_DIRECTORY {
    uint32_t   Characteristics;
    uint32_t   TimeDateStamp;
    uint16_t    MajorVersion;
    uint16_t    MinorVersion;
    uint16_t    NumberOfNamedEntries;
    uint16_t    NumberOfIdEntries;
 
} IMAGE_RESOURCE_DIRECTORY, *PIMAGE_RESOURCE_DIRECTORY;

#define IMAGE_RESOURCE_NAME_IS_STRING        0x80000000
#define IMAGE_RESOURCE_DATA_IS_DIRECTORY     0x80000000

 














typedef struct _IMAGE_RESOURCE_DIRECTORY_ENTRY {
    uint32_t   Name;
    uint32_t   OffsetToData;
} IMAGE_RESOURCE_DIRECTORY_ENTRY, *PIMAGE_RESOURCE_DIRECTORY_ENTRY;

 








typedef struct _IMAGE_RESOURCE_DIRECTORY_STRING {
    uint16_t    Length;
    char    NameString[ 1 ];
} IMAGE_RESOURCE_DIRECTORY_STRING, *PIMAGE_RESOURCE_DIRECTORY_STRING;


typedef struct _IMAGE_RESOURCE_DIR_STRING_U {
    uint16_t      Length;
    wchar_t NameString[ 1 ];
} IMAGE_RESOURCE_DIR_STRING_U, *PIMAGE_RESOURCE_DIR_STRING_U;

 








typedef struct _IMAGE_RESOURCE_DATA_ENTRY {
    uint32_t   OffsetToData;
    uint32_t   Size;
    uint32_t   CodePage;
    uint32_t   Reserved;
} IMAGE_RESOURCE_DATA_ENTRY, *PIMAGE_RESOURCE_DATA_ENTRY;

 



typedef struct _IMAGE_LOAD_CONFIG_DIRECTORY {
    uint32_t   Characteristics;
    uint32_t   TimeDateStamp;
    uint16_t    MajorVersion;
    uint16_t    MinorVersion;
    uint32_t   GlobalFlagsClear;
    uint32_t   GlobalFlagsSet;
    uint32_t   CriticalSectionDefaultTimeout;
    uint32_t   DeCommitFreeBlockThreshold;
    uint32_t   DeCommitTotalFreeThreshold;
    uint32_t   Reserved[ 8 ];
} IMAGE_LOAD_CONFIG_DIRECTORY, *PIMAGE_LOAD_CONFIG_DIRECTORY;


 






typedef struct _IMAGE_RUNTIME_FUNCTION_ENTRY {
    uint32_t BeginAddress;
    uint32_t EndAddress;
    void*  ExceptionHandler;
    void*  HandlerData;
    uint32_t PrologEndAddress;
} IMAGE_RUNTIME_FUNCTION_ENTRY, *PIMAGE_RUNTIME_FUNCTION_ENTRY;

 



typedef struct _IMAGE_DEBUG_DIRECTORY {
    uint32_t   Characteristics;
    uint32_t   TimeDateStamp;
    uint16_t    MajorVersion;
    uint16_t    MinorVersion;
    uint32_t   Type;
    uint32_t   SizeOfData;
    uint32_t   AddressOfRawData;
    uint32_t   PointerToRawData;
} IMAGE_DEBUG_DIRECTORY, *PIMAGE_DEBUG_DIRECTORY;

#define IMAGE_DEBUG_TYPE_UNKNOWN          0
#define IMAGE_DEBUG_TYPE_COFF             1
#define IMAGE_DEBUG_TYPE_CODEVIEW         2
#define IMAGE_DEBUG_TYPE_FPO              3
#define IMAGE_DEBUG_TYPE_MISC             4
#define IMAGE_DEBUG_TYPE_EXCEPTION        5
#define IMAGE_DEBUG_TYPE_FIXUP            6
#define IMAGE_DEBUG_TYPE_RESERVED6        7
#define IMAGE_DEBUG_TYPE_RESERVED7        8

typedef struct _IMAGE_COFF_SYMBOLS_HEADER {
    uint32_t   NumberOfSymbols;
    uint32_t   LvaToFirstSymbol;
    uint32_t   NumberOfLinenumbers;
    uint32_t   LvaToFirstLinenumber;
    uint32_t   RvaToFirstByteOfCode;
    uint32_t   RvaToLastByteOfCode;
    uint32_t   RvaToFirstByteOfData;
    uint32_t   RvaToLastByteOfData;
} IMAGE_COFF_SYMBOLS_HEADER, *PIMAGE_COFF_SYMBOLS_HEADER;

#define FRAME_FPO   0
#define FRAME_TRAP  1
#define FRAME_TSS   2

#ifdef _MSC_VER
#pragma warning(disable:4214)
#endif
typedef struct _FPO_DATA {
    uint32_t       ulOffStart;              
    uint32_t       cbProcSize;              
    uint32_t       cdwLocals;               
    uint16_t        cdwParams;               
    uint16_t        cbProlog : 8;            
    uint16_t        cbRegs   : 3;            
    uint16_t        fHasSEH  : 1;            
    uint16_t        fUseBP   : 1;            
    uint16_t        reserved : 1;            
    uint16_t        cbFrame  : 2;            
} FPO_DATA, *PFPO_DATA;
#define SIZEOF_RFPO_DATA 16
#ifdef _MSC_VER
#pragma warning(default:4214)
#endif

#define IMAGE_DEBUG_MISC_EXENAME    1

typedef struct _IMAGE_DEBUG_MISC {
    uint32_t       DataType;                
    uint32_t       Length;                  
                                         
    uint8_t        Unicode;                 
    uint8_t        Reserved[ 3 ];
    uint8_t        Data[ 1 ];               
} IMAGE_DEBUG_MISC, *PIMAGE_DEBUG_MISC;


 



















typedef struct _IMAGE_SEPARATE_DEBUG_HEADER {
    uint16_t       Signature;
    uint16_t       Flags;
    uint16_t       Machine;
    uint16_t       Characteristics;
    uint32_t       TimeDateStamp;
    uint32_t       CheckSum;
    uint32_t       ImageBase;
    uint32_t       SizeOfImage;
    uint32_t       NumberOfSections;
    uint32_t       ExportedNamesSize;
    uint32_t       DebugDirectorySize;
    uint32_t       Reserved[ 3 ];
} IMAGE_SEPARATE_DEBUG_HEADER, *PIMAGE_SEPARATE_DEBUG_HEADER;

#define IMAGE_SEPARATE_DEBUG_SIGNATURE 0x4944

#endif  


#ifdef USES_COMPLUS20
 


typedef struct IMAGE_COR20_HEADER
{
     
    uint32_t                  cb;
    uint16_t                  MajorRuntimeVersion;
    uint16_t                  MinorRuntimeVersion;

     
    IMAGE_DATA_DIRECTORY    MetaData;
    uint32_t                  Flags;
    uint32_t                  EntryPointToken;

     
    IMAGE_DATA_DIRECTORY    Resources;
    IMAGE_DATA_DIRECTORY    StrongNameSignature;

     
    IMAGE_DATA_DIRECTORY    CodeManagerTable;
    IMAGE_DATA_DIRECTORY    VTableFixups;
    IMAGE_DATA_DIRECTORY    ExportAddressTableJumps;

     
    IMAGE_DATA_DIRECTORY    EEInfoTable;
    IMAGE_DATA_DIRECTORY    HelperTable;
    IMAGE_DATA_DIRECTORY    DynamicInfo;
    IMAGE_DATA_DIRECTORY    DelayLoadInfo;
    IMAGE_DATA_DIRECTORY    ModuleImage;
    IMAGE_DATA_DIRECTORY    ExternalFixups;
    IMAGE_DATA_DIRECTORY    RidMap;
    IMAGE_DATA_DIRECTORY    DebugMap;

     
    IMAGE_DATA_DIRECTORY    IPMap;

} IMAGE_COR20_HEADER;

#endif   

#ifdef _MSC_VER
#pragma pack ()
#endif

 


