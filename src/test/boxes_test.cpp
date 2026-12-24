// Tests of state, class and entity relationship diagrams: each form of
// their source read as text (dgshow), each reason one isn't drawn for, where
// their boxes, texts and notes are (flowlaid), and scenes as printscene
// prints them. What holds of every scene is diagram_test.cpp's, on random
// ones of each kind.
#define STATE "stateDiagram-v2\n"
#define CLASS "classDiagram\n"
#define ER    "erDiagram\n"

static void test_boxesparse(Test *t)
{
    static struct { Str name, src, want; } const cases[] = {
        // States
        {"states", STATE "[*] --> Still\nStill --> [*]\nStill --> Moving\nMoving --> Crash\n"
         "Crash --> [*]",
         "TB\n0 dot \n1 (Still)\n2 stop \n3 (Moving)\n4 (Crash)\n0 --> 1\n1 --> 2\n1 --> 3\n"
         "3 --> 4\n4 --> 2\n"},
        {"one state", "stateDiagram\nidle",
         "TB\n0 (idle)\n"},
        {"texts", STATE "state \"Waiting for input\" as s1\ns2 : Second state\n"
         "s2 : has a line more\ns1 --> s2: A transition\nstate s3\ns3\ns1-->s3:text\n"
         "s3 -->s1 : more text : with colon",
         "TB\n0 (Waiting for input)\n1 table Second state\n    has a line more\n2 (s3)\n"
         "0 --> 1 \"A transition\"\n0 --> 2 \"text\"\n2 --> 0 \"more text : with colon\"\n"},
        {"a text of a declared state", STATE "state \"Label\" as a\na : one\na : two<br>three\n"
         "state b : text\nstate c as \"Named\"\nstate \"\" as d",
         "TB\n0 table Label\n    one\n    two\nthree\n1 (text)\n2 (Named)\n3 (d)\n"},
        {"composites", STATE "[*] --> First\nstate First {\n  [*] --> second\n  state Second {\n"
         "    direction LR\n    [*] --> x\n    x --> [*]\n  }\n  second --> [*]\n}\n"
         "state \"The third\" as Third {\n  y\n}\nFirst --> Third",
         "TB\ngroup 0 \"First\" TB\ngroup 1 \"Second\" in 0 LR\ngroup 2 \"The third\" TB\n"
         "0 dot \n1 dot  in 0\n2 (second) in 0\n3 dot  in 1\n4 (x) in 1\n5 stop  in 1\n"
         "6 stop  in 0\n7 (y) in 2\n0 --> ~0\n1 --> 2\n3 --> 4\n4 --> 5\n2 --> 6\n~0 --> ~2\n"},
        {"a composite's texts", STATE "A : a title\nstate A {\n  x\n}\nstate B {\n  y\n}\n"
         "B : its title\nB : and more\nB --> A",
         "TB\ngroup 0 \"a title\" TB\ngroup 1 \"its title|and more\" TB\n0 (x) in 0\n1 (y) in 1\n"
         "~1 --> ~0\n"},
        {"an empty composite", STATE "state A {\n}\nstate \"Bee\" as B { }\nA --> B",
         "TB\n0 (A)\n1 (Bee)\n0 --> 1\n"},
        {"where a state is", STATE "s1 --> s2\nstate X {\n  s1 --> s3\n}\nstate Y {\n"
         "  s1 --> s4\n}\ns3 --> s4\nX --> Y",
         "TB\ngroup 0 \"X\" TB\ngroup 1 \"Y\" TB\n0 (s1) in 1\n1 (s2)\n2 (s3) in 0\n3 (s4) in 1\n"
         "0 --> 1\n0 --> 2\n0 --> 3\n2 --> 3\n~0 --> ~1\n"},
        {"a state in a composite in it", STATE "state X {\n  state Y {\n    a --> b\n  }\n"
         "  a --> c\n}\nY --> c",
         "TB\ngroup 0 \"X\" TB\ngroup 1 \"Y\" in 0 TB\n0 (a) in 1\n1 (b) in 1\n2 (c) in 0\n"
         "0 --> 1\n0 --> 2\n~1 --> 2\n"},
        {"a composite within itself", STATE "state X {\n  state X {\n    a\n  }\n}",
         "TB\ngroup 0 \"X\" TB\ngroup 1 \"X\" in 0 TB\n0 (a) in 1\n"},
        {"regions", STATE "state Active {\n  direction LR\n  [*] --> a\n  --\n  [*] --> b\n"
         "  direction BT\n  --\n}\nstate One {\n  --\n  c --> d\n}",
         "TB\ngroup 0 \"Active\" LR\ngroup 1 \"\" in 0 LR dashed\ngroup 2 \"\" in 0 BT dashed\n"
         "group 3 \"One\" TB\n0 dot  in 1\n1 (a) in 1\n2 dot  in 2\n3 (b) in 2\n4 (c) in 3\n"
         "5 (d) in 3\n0 --> 1\n2 --> 3\n4 --> 5\n"},
        {"three regions, and what follows", STATE "state A {\n  a\n  --\n  b\n  state B {\n"
         "    x\n  }\n  --\n  c\n}\nd",
         "TB\ngroup 0 \"A\" TB\ngroup 1 \"\" in 0 TB dashed\ngroup 2 \"\" in 0 TB dashed\n"
         "group 3 \"B\" in 2 TB\ngroup 4 \"\" in 0 TB dashed\n0 (a) in 1\n1 (b) in 2\n"
         "2 (x) in 3\n3 (c) in 4\n4 (d)\n"},
        {"regions at the root", STATE "a --> b\n--\nc --> d",
         "TB\n0 (a)\n1 (b)\n2 (c)\n3 (d)\n0 --> 1\n2 --> 3\n"},
        {"fork, join and choice", STATE "state f <<fork>>\nstate j <<join>>\nstate c <<choice>>\n"
         "state f2 [[fork]]\n[*] --> f\nf --> A\nf --> B\nA --> j\nB --> j\nj --> c\n"
         "c --> [*] : if n < 0\nc --> f2 : if n >= 0",
         "TB\n0 bar \n1 bar \n2 {}\n3 bar \n4 dot \n5 (A)\n6 (B)\n7 stop \n4 --> 0\n0 --> 5\n"
         "0 --> 6\n5 --> 1\n6 --> 1\n1 --> 2\n2 --> 7 \"if n < 0\"\n2 --> 3 \"if n >= 0\"\n"},
        {"texts of a fork and a choice", STATE "state f <<fork>>\nstate c <<choice>>\n"
         "f : two at once\nc : ready?\nf --> c",
         "TB\n0 (two at once)\n1 {ready?}\n0 --> 1\n"},
        {"starts and ends by name", STATE "state s <<start>>\nstate e <<end>>\ns --> e",
         "TB\n0 dot \n1 stop \n0 --> 1\n"},
        {"notes", STATE "a --> b\nnote right of a\n  Several lines\n  of it\nend note\n"
         "note left of b : to the left: here\nnote right of b : first; second\nstate C {\n  c\n"
         "  note right of c : inside\n}\nnote left of C : outside\nnote over a : like right",
         "TB\ngroup 0 \"C\" TB\n0 (a)\n1 (b)\n2 (c) in 0\n0 --> 1\n"
         "note right of 0 \"Several lines|of it\"\nnote left of 1 \"to the left: here\"\n"
         "note right of 1 \"first; second\"\nnote right of 2 \"inside\"\n"
         "note left of ~0 \"outside\"\nnote right of 0 \"like right\"\n"},
        {"a note comes first", STATE "note right of a : before it\nstate a {\n  b\n}",
         "TB\ngroup 0 \"a\" TB\n0 (b) in 0\nnote right of ~0 \"before it\"\n"},
        {"a floating note", STATE "note \"This one floats\" as N1\na --> b",
         "TB\n0 note This one floats\n1 (a)\n2 (b)\n1 --> 2\n"},
        {"directions", STATE "direction LR\ndirection TB\na --> b\nstate c {\n  direction RL\n"
         "  d\n  direction BT\n}",
         "LR\ngroup 0 \"c\" BT\n0 (a)\n1 (b)\n2 (d) in 0\n0 --> 1\n"},
        {"words with no meaning here", STATE "scale 350 width\nhide empty description\n"
         "click a \"https://example.com\" \"tip\"\na --> b",
         "TB\n0 (a)\n1 (b)\n0 --> 1\n"},
        {"comments", STATE "%% a line\na --> b %% after it\n# another\nb --> c # not one\n"
         "c : text %% kept",
         "TB\n0 (a)\n1 (b)\n2 (text)\n0 --> 1\n1 --> 2\n"},
        {"statements on one line", "stateDiagram-v2; a --> b; b --> c : x; c --> d : fail; retry\n"
         "state e { f --> g; g --> h }",
         "TB\ngroup 0 \"e\" TB\n0 (a)\n1 (b)\n2 (c)\n3 (d)\n4 (f) in 0\n5 (g) in 0\n6 (h) in 0\n"
         "0 --> 1\n1 --> 2 \"x\"\n2 --> 3 \"fail; retry\"\n4 --> 5\n5 --> 6\n"},
        {"where a text ends", STATE "a : x;\na --> b : y; b --> c\n"
         "c : z; note left of c : n; direction LR\nb : &lt;1&gt;; again\nb : a;",
         "LR\n0 (x)\n1 table <1>; again\n    a\n2 (z)\n0 --> 1 \"y\"\n1 --> 2\n"
         "note left of 2 \"n\"\n"},
        {"a label over a link's text", STATE "state \"x y\" as a : more\na -->|one| b : two\n"
         "b --> c : ;",
         "TB\n0 table x y\n    more\n1 (b)\n2 (c)\n0 --> 1 \"one\"\n1 --> 2\n"},
        {"looks", STATE "classDef hot fill:#f96,stroke:#333,stroke-width:4px\n"
         "classDef cold stroke-dasharray: 5 5\na:::hot --> b:::cold\nc\nclass c, d hot\n"
         "style d fill:#efe\nstate g {\n  h\n}\nclass g hot",
         "TB\ngroup 0 \"g\" TB #c84300 heavy\n0 (a) #c84300 heavy\n1 (b) dashed\n"
         "2 (c) #c84300 heavy\n3 (h) in 0\n0 --> 1\n"},
        {"a class in brackets before a link", STATE "[*] --> a:::x\na:::x --> [*]\n"
         "classDef x fill:#fff",
         "TB\n0 dot \n1 (a)\n2 stop \n0 --> 1\n1 --> 2\n"},
        {"a title and names for a reader", "---\ntitle: From the front\n---\nstateDiagram-v2\n"
         "accTitle: The name\naccDescr: What it is\na",
         "title \"From the front\"\nTB\n0 (a)\n"},
        {"a title by statement", STATE "title My states\na --> b",
         "title \"My states\"\nTB\n0 (a)\n1 (b)\n0 --> 1\n"},
        {"names of several words", STATE "Order Placed --> In Transit : ship\n"
         "In Transit --> \"Not there yet\"\norder-paid --> Order Placed\n"
         "\"Not there yet\" --> order-paid\nstate \"x\" as Order Placed",
         "TB\n0 (x)\n1 (In Transit)\n2 (Not there yet)\n3 (order-paid)\n0 --> 1 \"ship\"\n"
         "1 --> 2\n3 --> 0\n2 --> 3\n"},
        {"other arrows", STATE "a -> b\nb ==> c\nc -.-> d : dots\nd -->|text| a\na -- why --> c\n"
         "a → b",
         "TB\n0 (a)\n1 (b)\n2 (c)\n3 (d)\n0 --> 1\n1 ==> 2\n2 -.-> 3 \"dots\"\n3 --> 0 \"text\"\n"
         "0 --> 2 \"why\"\n0 --> 1\n"},
        {"a composite without its word", STATE "Order {\n  a --> b\n}\nstate Paid{\nc\n}",
         "TB\ngroup 0 \"Order\" TB\ngroup 1 \"Paid\" TB\n0 (a) in 0\n1 (b) in 0\n2 (c) in 1\n"
         "0 --> 1\n"},
        {"a chain", STATE "a --> b --> c : text",
         "TB\n0 (a)\n1 (b)\n2 (c)\n0 --> 1\n1 --> 2 \"text\"\n"},
        {"one's own", STATE "a --> a : again\nstate X {\n  b\n}\nX --> X",
         "TB\ngroup 0 \"X\" TB\n0 (a)\n1 (b) in 0\n0 --> 0 \"again\"\n~0 --> ~0\n"},
        {"markdown and entities", STATE "a : **bold** and _it_ but snake_case_name\n"
         "a --> b : 5 &gt; 3 #amp; \"so\"\nstate \"`code` *b*\" as b",
         "TB\n0 (bold and it but snake_case_name)\n1 (`code` b)\n0 --> 1 \"5 > 3 & \"so\"\"\n"},
        {"names with dots and marks", STATE "v1.2 --> v1.3.\nv1.3. --> a/b\na/b --> c++\n"
         "c++ --> d(1)",
         "TB\n0 (v1.2)\n1 (v1.3.)\n2 (a/b)\n3 (c++)\n4 (d(1))\n0 --> 1\n1 --> 2\n2 --> 3\n"
         "3 --> 4\n"},
        {"the start of a composite", STATE "[*] --> A\nstate A {\n  [*] --> [*]\n}\nA --> [*]",
         "TB\ngroup 0 \"A\" TB\n0 dot \n1 dot  in 0\n2 stop  in 0\n3 stop \n0 --> ~0\n1 --> 2\n"
         "~0 --> 3\n"},
        {"why no arrow's end", STATE "a -->",
         "why: line 2: no state after the link"},
        {"why not a link", STATE "a b [c]",
         "why: line 2: can't read a b"},
        {"why no end note", STATE "note right of a\ntext",
         "why: line 2: no end note for its note"},
        {"why a note of nothing", STATE "note right of : x",
         "why: line 2: a note without what it is about"},
        {"why into itself", STATE "state A {\n  b\n}\nA --> b",
         "why: line 5: a link from a group to what is in it"},
        {"why nothing", STATE "%% only this",
         "why: nothing to draw"},
        {"names that begin with a keyword", STATE "[*] --> Title Screen\n"
         "Title Screen --> State A : start\nState A --> Scale up : grow\n"
         "Scale up --> State A : done\nHide menu --> Click button\nClass full --> Style applied\n"
         "Note taken --> Direction found\nDirection found --> [*]\nstate B --> C",
         "TB\n0 dot \n1 (Title Screen)\n2 (State A)\n3 (Scale up)\n4 (Hide menu)\n"
         "5 (Click button)\n6 (Class full)\n7 (Style applied)\n8 (Note taken)\n"
         "9 (Direction found)\n10 stop \n11 (B)\n12 (C)\n0 --> 1\n1 --> 2 \"start\"\n"
         "2 --> 3 \"grow\"\n3 --> 2 \"done\"\n4 --> 5\n6 --> 7\n8 --> 9\n9 --> 10\n11 --> 12\n"},
        {"nothing said, and a comment after a note's end", STATE "Idle:\nIdle --> Busy\n"
         "note right of Busy\ntext\nend note %% c\nBusy --> Idle",
         "TB\n0 (Idle)\n1 (Busy)\n0 --> 1\n1 --> 0\nnote right of 1 \"text\"\n"},
        {"state after a link, and before a text", STATE "state A --> state B\n"
         "state B --> state C : on\nstate C --> state machine ready\nB --> state\n"
         "state --> state : itself\nState D : waits\nState D --> A\nState E\nScale up : grows",
         "TB\n0 (A)\n1 (B)\n2 (C)\n3 (state machine ready)\n4 (state)\n5 (waits)\n6 (E)\n"
         "7 (grows)\n0 --> 1\n1 --> 2 \"on\"\n2 --> 3\n1 --> 4\n4 --> 4 \"itself\"\n5 --> 0\n"},
        {"a composite before the first --", STATE "state A {\n  state B {\n    x\n  }\n  --\n"
         "  y\n}",
         "TB\ngroup 0 \"A\" TB\ngroup 1 \"\" in 0 TB dashed\ngroup 2 \"\" in 0 TB dashed\n"
         "group 3 \"B\" in 1 TB\n0 (x) in 3\n1 (y) in 2\n"},
        {"a composite that a later one mentions", STATE "state A {\n  x\n}\nstate B {\n"
         "  A --> y\n}",
         "TB\ngroup 0 \"B\" TB\ngroup 1 \"A\" in 0 TB\n0 (x) in 1\n1 (y) in 0\n~1 --> 1\n"},
        {"why its mark isn't closed", STATE "state f <<fork>\nf --> a\nstate j <<join>>",
         "why: line 2: can't read <<fork>"},
        {"why nothing after as", STATE "state X as",
         "why: line 2: can't read as"},
        {"directives after one another", "%%{init: {}}%%%%{a}%% %%{b\n}%%stateDiagram-v2\n"
         "%%{c}%%a --> b\nb --> c : %%{d}%%",
         "TB\n0 (a)\n1 (b)\n2 (c)\n0 --> 1\n1 --> 2\n"},
        {"the keyword with a capital", STATE "[*] --> Idle\nState Idle : waiting for input\n"
         "State Busy:::hot\nIdle --> Busy : start\nClass started : at nine\n"
         "Note saved : on disk\nNote right of Busy : a note\nclass Idle hot\nScale up:::hot",
         "TB\n0 dot \n1 (waiting for input)\n2 (Busy)\n3 (at nine)\n4 (on disk)\n0 --> 1\n"
         "1 --> 2 \"start\"\nnote right of 2 \"a note\"\n"},
        {"names with that word", STATE "a --> State B\nState B : waits\nState A : reads",
         "TB\n0 (a)\n1 (waits)\n2 (reads)\n0 --> 1\n"},
        {"names with that word, whatever the link", STATE "State A ==> State B\nState A : waits\n"
         "State B : works",
         "TB\n0 (waits)\n1 (works)\n0 ==> 1\n"},
        {"that word in one link's name", STATE "Idle --> Running\nRunning --> State Done\n"
         "State Idle : waits\nState Running : works\nState Done : rests\nDone --> Idle",
         "TB\n0 (waits)\n1 (works)\n2 (rests)\n3 (Done)\n0 --> 1\n1 --> 2\n3 --> 0\n"},
        {"nothing but that word", STATE "State Idle : waits\n"
         "State Busy : works; State Done : rests; or so\nState Idle : and waits\nstate Outer {\n"
         "  State In : x\n}",
         "TB\ngroup 0 \"Outer\" TB\n0 table waits\n    and waits\n1 (works)\n2 (rests; or so)\n"
         "3 (x) in 0\n"},
        {"that word where no link is", STATE "accDescr {\nState changes -> log\n}\n[*] --> Idle\n"
         "Idle --> Busy : on job -> State Busy\nState \"Red -> Green\" as RG\n"
         "State Outer { A --> B }\nState RG %% was Idle -> Busy\nState RG # was Idle -> Busy\n"
         "note right of RG\nState left -> State right\nend note\nBusy : {a} State b -> c\n"
         "State Idle:::hot --> RG\nState Idle : PDF -> text",
         "TB\ngroup 0 \"Outer\" TB\n0 dot \n1 (PDF -> text)\n2 ({a} State b -> c)\n"
         "3 (Red -> Green)\n4 (A) in 0\n5 (B) in 0\n0 --> 1\n1 --> 2 \"on job -> State Busy\"\n"
         "4 --> 5\n1 --> 3\nnote right of 3 \"State left -> State right\"\n"},
        {"a described link's text", STATE "accDescr { From a --> b }\na --> b",
         "TB\n0 (a)\n1 (b)\n0 --> 1\n"},

        // Classes
        {"classes", CLASS "class Animal\nVehicle <|-- Car\nclass Empty {\n}\nclass None{}",
         "TB\n0 table Animal\n1 table Vehicle\n2 table Car\n3 table Empty\n4 table None\n"
         "1 <|-- 2\n"},
        {"members", CLASS "class BankAccount{\n  +String owner\n  -BigDecimal balance\n  #count\n"
         "  ~pkg\n  +deposit(amount) bool\n  +withdraw(amount: int): int\n  close()\n}\n"
         "BankAccount : +String bank\nBankAccount : +open()",
         "TB\n0 table BankAccount\n    +String owner\n    -BigDecimal balance\n    #count\n"
         "    ~pkg\n    +String bank\n  - +deposit(amount) : bool\n"
         "    +withdraw(amount: int) : int\n    close()\n    +open()\n"},
        {"members from outside only", CLASS "Shape : noOfVertices\nShape : draw()",
         "TB\n0 table Shape\n    noOfVertices\n  - draw()\n"},
        {"abstract and static", CLASS "class A {\n  +speak()* void\n  +create()$ A\n"
         "  +area() float*\n  +make() A$\n  #count$\n  -name: String$\n  +abs*\n  +static of(x)\n"
         "}",
         "TB\n0 table A\n   _ #count\n   _ -name: String\n   / +abs\n  -/ +speak() : void\n"
         "   _ +create() : A\n   / +area() : float\n   _ +make() : A\n    +static of(x)\n"},
        {"marks close to what follows", CLASS "class A {\n  +f()*int\n  +g()$: int\n"
         "  +h() : int\n  +i()*\n  f(x)$\n  <<a\n  b>>\n}",
         "TB\n0 table A\n    <<a\n    b>>\n  -/ +f() : int\n   _ +g() : int\n    +h() : int\n"
         "   / +i()\n   _ f(x)\n"},
        {"generics", CLASS "class Square~Shape~{\n  int id\n  List~int~ position\n"
         "  setPoints(List~int~ points)\n  getMap() Map~string, List~Handler~~\n  ~pkg()\n"
         "  ~Square()\n}\nSquare : List~List~int~~ all\nclass List<T>\nList<T> --> Square",
         "TB\n0 table Square<Shape>\n    int id\n    List<int> position\n"
         "    List<List<int>> all\n  - setPoints(List<int> points)\n"
         "    getMap() : Map<string, List<Handler>>\n    ~pkg()\n    ~Square()\n1 table List<T>\n"
         "1 -->> 0\n"},
        {"C++ and Python", CLASS "class vec~T~ {\n  +operator[](size_t i) T\n"
         "  +operator==(const vec~T~ o) bool\n  +~vec()\n}\nclass Py {\n"
         "  +__init__(self, *args, **kw)\n  -_private: int = 0\n}",
         "TB\n0 table vec<T>\n  - +operator[](size_t i) : T\n"
         "    +operator==(const vec<T> o) : bool\n    +~vec()\n1 table Py\n"
         "    -_private: int = 0\n  - +__init__(self, *args, **kw)\n"},
        {"annotations", CLASS "class Shape{\n  <<interface>>\n  draw()\n}\n<<service>> Runner\n"
         "class Runner\nShape : <<abstract>>\nclass Color {\n  <<enumeration>>\n  RED\n  GREEN\n}",
         "TB\n0 table Shape above \"«interface»|«abstract»\"\n  - draw()\n"
         "1 table Runner above \"«service»\"\n2 table Color above \"«enumeration»\"\n    RED\n"
         "    GREEN\n"},
        {"annotations on its line", CLASS "class A <<interface>>\n"
         "class B[\"Label\"] <<service>> {\n  +x int\n}\nclass C:::hot <<one>> <<two>>\n"
         "<<three>> C\nclass D {\n  <<four\n  five>>\n}",
         "TB\n0 table A above \"«interface»\"\n1 table Label above \"«service»\"\n    +x int\n"
         "2 table C above \"«one»|«two»|«three»\"\n3 table D\n    <<four\n    five>>\n"},
        {"relations", CLASS "A <|-- B\nC *-- D\nE o-- F\nG <-- H\nI -- J\nK <.. L\nM <|.. N\n"
         "O .. P",
         "TB\n0 table A\n1 table B\n2 table C\n3 table D\n4 table E\n5 table F\n6 table G\n"
         "7 table H\n8 table I\n9 table J\n10 table K\n11 table L\n12 table M\n13 table N\n"
         "14 table O\n15 table P\n0 <|-- 1\n2 *-- 3\n4 <>-- 5\n6 <<-- 7\n8 -- 9\n10 <<-.- 11\n"
         "12 <|-.- 13\n14 -.- 15\n"},
        {"relations the other way", CLASS "A --|> B : Inheritance\nC --* D : Composition\n"
         "E --o F\nG --> H\nK ..> L\nM ..|> N",
         "TB\n0 table A\n1 table B\n2 table C\n3 table D\n4 table E\n5 table F\n6 table G\n"
         "7 table H\n8 table K\n9 table L\n10 table M\n11 table N\n0 --|> 1 \"Inheritance\"\n"
         "2 --* 3 \"Composition\"\n4 --<> 5\n6 -->> 7\n8 -.->> 9\n10 -.-|> 11\n"},
        {"names beside marks", CLASS "A --order\nA --o_b\nA --oé\nA --o b\norder-- A\nA*--B\n"
         "A-->B",
         "TB\n0 table A\n1 table order\n2 table o_b\n3 table oé\n4 table b\n5 table B\n0 -- 1\n"
         "0 -- 2\n0 -- 3\n0 --<> 4\n1 -- 0\n0 *-- 5\n0 -->> 5\n"},
        {"short lines and long ones", CLASS "A -> B\nA <|- C\nA ---- D\nA ....> E\nA ==> F",
         "TB\n0 table A\n1 table B\n2 table C\n3 table D\n4 table E\n5 table F\n0 -->> 1\n"
         "0 <|-- 2\n0 -- 3\n0 -.->> 4\n0 -->> 5\n"},
        {"names with colons", CLASS "std::vector --> A : x\nA : std::string s\nA:::hot\n"
         "class ns::B:::hot\nclassDef hot fill:#f96",
         "TB\n0 table std::vector\n1 table A #c84300\n    std::string s\n2 table ns::B #c84300\n"
         "0 -->> 1 \"x\"\n"},
        {"marks at both ends", CLASS "A <|--|> B\nC *--* D\nE o--> F\nG <--* H",
         "TB\n0 table A\n1 table B\n2 table C\n3 table D\n4 table E\n5 table F\n6 table G\n"
         "7 table H\n0 <|--|> 1\n2 *--* 3\n4 <>-->> 5\n6 <<--* 7\n"},
        {"lollipops", CLASS "bar ()-- foo\nClass01 --() bar",
         "TB\n0 table bar\n1 table foo\n2 table Class01\n0 ()-- 1\n2 --() 0\n"},
        {"cardinalities", CLASS "Customer \"1\" --> \"*\" Ticket\n"
         "Student \"1\" --> \"1..*\" Course\nGalaxy --> \"many\" Star : Contains\n"
         "A\"1\"-->\"2\"B:x",
         "TB\n0 table Customer\n1 table Ticket\n2 table Student\n3 table Course\n4 table Galaxy\n"
         "5 table Star\n6 table A\n7 table B\n0 \"1\" -->> \"*\" 1\n2 \"1\" -->> \"1..*\" 3\n"
         "4 -->> \"many\" 5 \"Contains\"\n6 \"1\" -->> \"2\" 7 \"x\"\n"},
        {"cardinalities without quotes", CLASS "A 1 --> 0..* B\nB 1..n -- n C : some\nC 1 *-- * D",
         "TB\n0 table A\n1 table B\n2 table C\n3 table D\n0 \"1\" -->> \"0..*\" 1\n"
         "1 \"1..n\" -- \"n\" 2 \"some\"\n2 \"1\" *-- \"*\" 3\n"},
        {"cardinalities that are none", CLASS "A \"\" --> \"\" B\nA n --> m\nA 2 --> B",
         "TB\n0 table A\n1 table B\n2 table m\n0 -->> 1\n0 \"n\" -->> 2\n0 \"2\" -->> 1\n"},
        {"labels and names", CLASS "class Animal[\"Animal with a label\"]\n"
         "class Car[\"Car **with** *! marks\"]\nAnimal --> Car\nclass `Odd Class!`\n"
         "`Odd Class!` --> A-B\nA-B --> C.D\nKäse --> 日本",
         "TB\n0 table Animal with a label\n1 table Car with *! marks\n2 table Odd Class!\n"
         "3 table A-B\n4 table C.D\n5 table Käse\n6 table 日本\n0 -->> 1\n2 -->> 3\n3 -->> 4\n"
         "5 -->> 6\n"},
        {"namespaces", CLASS "namespace Shapes {\n  class Triangle\n  class Rectangle {\n"
         "    double width\n  }\n}\nnamespace Company.Project {\n  class User\n}\n"
         "namespace Titled[\"The **title**\"] {\n  class Other\n}\nUser --> Triangle",
         "TB\ngroup 0 \"Shapes\"\ngroup 1 \"Company.Project\"\ngroup 2 \"The title\"\n"
         "0 table Triangle in 0\n1 table Rectangle in 0\n    double width\n2 table User in 1\n"
         "3 table Other in 2\n2 -->> 0\n"},
        {"namespaces in others", CLASS "namespace A {\n  namespace B {\n    class X\n  }\n"
         "  class Y\n}\nnamespace A.C {\n  class Z\n}\nX --> Y",
         "TB\ngroup 0 \"A\"\ngroup 1 \"B\" in 0\ngroup 2 \"C\" in 0\n0 table X in 1\n"
         "1 table Y in 0\n2 table Z in 2\n0 -->> 1\n"},
        {"after a class in a namespace", CLASS "namespace N {\n  class A {\n    x\n  }\n"
         "  class B { }\n  class C\n}\nclass D",
         "TB\ngroup 0 \"N\"\n0 table A in 0\n    x\n1 table B in 0\n2 table C in 0\n3 table D\n"},
        {"an empty namespace", CLASS "namespace N {\n}\nclass A",
         "TB\n0 table A\n1 [N]\n"},
        {"notes", CLASS "note \"By itself\"\nclass Duck\nnote for Duck \"can fly<br>can swim\"\n"
         "note for Duck \"another\"\nnote right of Duck : as elsewhere",
         "TB\n0 note By itself\n1 table Duck\nnote right of 1 \"can fly|can swim\"\n"
         "note right of 1 \"another\"\nnote right of 1 \"as elsewhere\"\n"},
        {"directions", CLASS "direction RL\nA --> B",
         "RL\n0 table A\n1 table B\n0 -->> 1\n"},
        {"looks", CLASS "class Animal:::hot\nclass Fish:::hot {\n  -int size\n}\n"
         "classDef hot fill:#f96\nclassDef big stroke-width:5px\ncssClass \"A,B\" big\nclass A\n"
         "class B\nstyle B fill:#bbf,stroke:#f66,stroke-dasharray: 5 5",
         "TB\n0 table Animal #c84300\n1 table Fish #c84300\n    -int size\n2 table A heavy\n"
         "3 table B #c80000 heavy dashed\n"},
        {"words with no meaning here", CLASS "class Shape\n"
         "link Shape \"https://www.github.com\" \"tip\"\n"
         "click Shape href \"https://www.github.com\" \"tip\"\ncallback Shape \"fn\" \"tip\"\n"
         "click Shape call fn() \"tip\"",
         "TB\n0 table Shape\n"},
        {"comments", CLASS "%% a class Shape {\nclass A { %% here\n  +x int %% kept\n"
         "  %% a line\n}\nA --> B %% after it",
         "TB\n0 table A\n    +x int\n1 table B\n0 -->> 1\n"},
        {"names for a reader", "---\ntitle: Bank\n---\nclassDiagram\naccTitle: The title\n"
         "accDescr {\n  Over\n  lines\n}\nclass A",
         "title \"Bank\"\nTB\n0 table A\n"},
        {"on one line", CLASS "class A { +x int }\nclass B { +x int; +y(); }\nclass C { +a\n"
         "  +b() }\nA --> B; B --> C : one; two",
         "TB\n0 table A\n    +x int\n1 table B\n    +x int\n  - +y()\n2 table C\n    +a\n"
         "  - +b()\n0 -->> 1\n1 -->> 2 \"one; two\"\n"},
        {"version two", "classDiagram-v2\nA --> A : self",
         "TB\n0 table A\n0 -->> 0 \"self\"\n"},
        {"a text after bars", CLASS "A -->|uses| B",
         "TB\n0 table A\n1 table B\n0 -->> 1 \"uses\"\n"},
        {"a member that looks like a relation", CLASS "class A {\n  -- one --\n  +x --> y\n"
         "  a : b\n}",
         "TB\n0 table A\n    -- one --\n    +x --> y\n    a : b\n"},
        {"why no class", CLASS "A -->",
         "why: line 2: no class after the relation"},
        {"why a mark alone", CLASS "A --> *",
         "why: line 2: can't read *"},
        {"why no such", CLASS "class",
         "TB\n0 table class\n"},
        {"why no closing", CLASS "class A {\n  +x",
         "why: line 2: no } for its {"},
        {"why no closing of a label", CLASS "class A[\"x",
         "why: line 2: no ] after \"x"},
        {"why not a statement", CLASS "A B C",
         "why: line 2: can't read B C"},
        {"why not a class's", CLASS "class A junk",
         "why: line 2: can't read junk"},
        {"why a namespace without a name", CLASS "namespace {\n}",
         "TB\n0 table namespace\n"},
        {"why into itself", CLASS "namespace N {\nclass A\n}\nN --> A",
         "TB\ngroup 0 \"N\"\n0 table A in 0\n1 table N\n1 -->> 0\n"},
        {"entities and quotes in members", CLASS "class Cart {\n    +items: List&lt;Item&gt;\n"
         "    +total() Map&lt;string, int&gt;; -n #35;\n    +split(sep = \";\") string\n"
         "    +join(sep = ';') string;\n}\nCart : +more List&lt;Item&gt;",
         "TB\n0 table Cart\n    +items: List<Item>\n    -n #\n    +more List<Item>\n"
         "  - +total() : Map<string, int>\n    +split(sep = \";\") : string\n"
         "    +join(sep = ';') : string\n"},
        {"where a class named in a namespace is", CLASS "class Database {\n    +query()\n}\n"
         "namespace Domain {\n    class Order\n    Repo --> Database\n"
         "    Order --> PaymentService : pays with\n}\nnamespace Services {\n"
         "    class PaymentService {\n        +charge()\n    }\n    Only : +x\n}\nclass Order {\n"
         "    +id\n}",
         "TB\ngroup 0 \"Domain\"\ngroup 1 \"Services\"\n0 table Database\n  - +query()\n"
         "1 table Order in 0\n    +id\n2 table Repo in 0\n3 table PaymentService in 1\n"
         "  - +charge()\n4 table Only in 1\n    +x\n2 -->> 0\n1 -->> 3 \"pays with\"\n"},
        {"names that are keywords", CLASS "title <|-- movie_title\nstyle \"1\" --> \"2\" title\n"
         "link -- click",
         "TB\n0 table title\n1 table movie_title\n2 table style\n3 table link\n4 table click\n"
         "0 <|-- 1\n2 \"1\" -->> \"2\" 0\n3 -- 4\n"},
        {"classes only named in a namespace", CLASS "namespace N {\n    Repo --> Db\n"
         "    Log : +x\n    Cache {\n        +y\n    }\n}\nDb --> Disk\nclass Disk",
         "TB\ngroup 0 \"N\"\n0 table Repo in 0\n1 table Db in 0\n2 table Log in 0\n    +x\n"
         "3 table Cache in 0\n    +y\n4 table Disk\n0 -->> 1\n1 -->> 4\n"},
        {"titles that aren't relations", CLASS "title 2024 -- Orders\nA --> B",
         "title \"2024 -- Orders\"\nTB\n0 table A\n1 table B\n0 -->> 1\n"},
        {"generics side by side", CLASS "class M {\n  +merge(List~A~ a, List~B~ b) Map~K, V~\n}",
         "TB\n0 table M\n  - +merge(List<A> a, List<B> b) : Map<K, V>\n"},
        {"why a stereotype isn't closed", CLASS "class A <<interface>\nA --> B\n"
         "class C <<service>>",
         "why: line 2: can't read <<interface>"},
        {"why a stereotype isn't closed, before its class", CLASS "<<interface> A\n"
         "class C <<service>>",
         "why: line 2: can't read <<interface> A"},
        {"why a class has no end", CLASS "class Animal {\n  +String name\nclass Dog {\n"
         "  +bark()\n}\nAnimal <|-- Dog",
         "why: line 2: no } for its {"},
        {"a member with brackets of its own", CLASS "class A {\n  +set({x, y} p) {z}\n}",
         "TB\n0 table A\n  - +set({x, y} p) : {z}\n"},

        // Entities
        {"relations", ER "CUSTOMER ||--o{ ORDER : places\nORDER ||--|{ LINE-ITEM : contains\n"
         "CUSTOMER }|..|{ DELIVERY-ADDRESS : uses\nA |o--o| B : \"zero or one\"\n"
         "A }o--o{ B : \"\"",
         "TB\n0 table CUSTOMER\n1 table ORDER\n2 table LINE-ITEM\n3 table DELIVERY-ADDRESS\n"
         "4 table A\n5 table B\n0 ||--o{ 1 \"places\"\n1 ||--|{ 2 \"contains\"\n"
         "0 }|-.-|{ 3 \"uses\"\n4 |o--o| 5 \"zero or one\"\n4 }o--o{ 5\n"},
        {"relations in words", ER "CAR 1 to zero or more DRIVER : allows\n"
         "PERSON many(0) optionally to 0+ DRIVER : is\n"
         "MAKER only one to one or more CAR : makes\nA one to many B : r\n"
         "A one or many to zero or one C : r\nA many(1) to 1+ D : r\nA one or zero to many E : r",
         "TB\n0 table CAR\n1 table DRIVER\n2 table PERSON\n3 table MAKER\n4 table A\n5 table B\n"
         "6 table C\n7 table D\n8 table E\n0 ||--o{ 1 \"allows\"\n2 }o-.-o{ 1 \"is\"\n"
         "3 ||--|{ 0 \"makes\"\n4 ||--o{ 5 \"r\"\n4 }|--o| 6 \"r\"\n4 }|--|{ 7 \"r\"\n"
         "4 |o--o{ 8 \"r\"\n"},
        {"attributes", ER "CAR {\n  string plate PK\n  string make\n  string[] parts\n"
         "  string(99) name \"Only 99 characters\"\n  int id PK, FK \"both\"\n"
         "  uuid other FK,UK\n}\nCAR ||--|| B : is",
         "TB\n0 table CAR\n    plate | string | PK\n    make | string\n    parts | string[]\n"
         "    name | string(99) |  | Only 99 characters\n    id | int | PK, FK | both\n"
         "    other | uuid | FK, UK\n1 table B\n0 ||--|| 1 \"is\"\n"},
        {"types of several parts", ER "USER {\n  varchar(255) email UK \"unique, not null\"\n"
         "  decimal(10,2) balance\n  timestamp with time zone at\n  text? bio\n  List<int> all\n"
         "  int\n}",
         "TB\n0 table USER\n    email | varchar(255) | UK | unique, not null\n"
         "    balance | decimal(10,2)\n    at | timestamp with time zone\n    bio | text?\n"
         "    all | List<int>\n    int\n"},
        {"one line of attributes", ER "USER { int id PK \"the id\" string name }\n"
         "B { int a, int b; int c }",
         "TB\n0 table USER\n    id | int | PK | the id\n    name | string\n1 table B\n"
         "    a | int\n    b | int\n    c | int\n"},
        {"comments that aren't closed", ER "A {\n  int a \"no end\n  int b \"\"\n"
         "  int c \"x\" y\n}",
         "TB\n0 table A\n    a | int |  | no end\n    b | int\n    c | int |  | x\n    y\n"},
        {"names", ER "\"Order Item\" ||--|| Product : \"refers to\"\n"
         "\"Order Item\" { int id PK }\np[Person] { string first }\na[\"Customer **Account**\"]\n"
         "p ||--o| a : has\np[Again]",
         "TB\n0 table Order Item\n    id | int | PK\n1 table Product\n2 table Person\n"
         "    first | string\n3 table Customer Account\n0 ||--|| 1 \"refers to\"\n"
         "2 ||--o| 3 \"has\"\n"},
        {"without a role", ER "A ||--o{ B\nB }|--|| C:x",
         "TB\n0 table A\n1 table B\n2 table C\n0 ||--o{ 1\n1 }|--|| 2 \"x\"\n"},
        {"sloppy marks", ER "A |--o{ B : one bar\nA o|--|{ B : turned\nA }--{ B : no more\n"
         "A o{--|| B : turned as well\nA || -- o{ D : apart",
         "TB\n0 table A\n1 table B\n2 table D\n0 ||--o{ 1 \"one bar\"\n0 |o--|{ 1 \"turned\"\n"
         "0 }--{ 1 \"no more\"\n0 }o--|| 1 \"turned as well\"\n0 ||--o{ 2 \"apart\"\n"},
        {"lines", ER "A ||..o{ B : dots\nA ||.-o{ B : a dash\nA ||-.o{ B : other\n"
         "A ||--o{ B : solid",
         "TB\n0 table A\n1 table B\n0 ||-.-o{ 1 \"dots\"\n0 ||-.-o{ 1 \"a dash\"\n"
         "0 ||-.-o{ 1 \"other\"\n0 ||--o{ 1 \"solid\"\n"},
        {"an entity by itself", ER "A\nB {\n}\nC {}",
         "TB\n0 table A\n1 table B\n2 table C\n"},
        {"comments", ER "%% a line\nA ||--o{ B : has %% after it\nA { %% here\n"
         "  int id %% there\n  %% a line\n}",
         "TB\n0 table A\n    id | int\n1 table B\n0 ||--o{ 1 \"has\"\n"},
        {"looks", ER "CAR:::hot {\n  string id\n}\nPERSON:::hot ||--|| HOUSE:::cold : has\n"
         "classDef hot fill:#f96\nclassDef cold stroke:#0f0,stroke-width:4px\nclass HOUSE hot\n"
         "style CAR fill:#eee",
         "TB\n0 table CAR\n    id | string\n1 table PERSON #c84300\n2 table HOUSE #00c800 heavy\n"
         "1 ||--|| 2 \"has\"\n"},
        {"directions", ER "direction LR\nA ||--o{ B : has",
         "LR\n0 table A\n1 table B\n0 ||--o{ 1 \"has\"\n"},
        {"a title and names for a reader", ER "title Shop\naccTitle: The shop\n"
         "accDescr: What is in it\nA ||--|| B : is",
         "title \"Shop\"\nTB\n0 table A\n1 table B\n0 ||--|| 1 \"is\"\n"},
        {"on one line", "erDiagram; A ||--o{ B : has; B ||--o{ C : has; again",
         "TB\n0 table A\n1 table B\n2 table C\n0 ||--o{ 1 \"has\"\n1 ||--o{ 2 \"has; again\"\n"},
        {"its own", ER "A |o--o{ A : \"replies to\"",
         "TB\n0 table A\n0 |o--o{ 0 \"replies to\"\n"},
        {"keys as names", ER "A {\n  int PK\n  int key\n  FK a\n}",
         "TB\n0 table A\n    int |  | PK\n    key | int\n    a | FK\n"},
        {"a word like a mark", ER "one ||--o{ many : has\nto ||--|| x : y",
         "TB\n0 table one\n1 table many\n2 table to\n3 table x\n0 ||--o{ 1 \"has\"\n"
         "2 ||--|| 3 \"y\"\n"},
        {"a role without its colon", ER "A ||--o{ B has",
         "why: line 2: can't read has"},
        {"why no entity", ER "A ||--o{",
         "why: line 2: no entity after the relation"},
        {"why no closing", ER "A {\n  int id",
         "why: line 2: no } for its {"},
        {"why no closing of a name", ER "a[\"x",
         "why: line 2: no ] after \"x"},
        {"why not a statement", ER "A B",
         "why: line 2: can't read B"},
        {"why not a relation", ER "A ||-o{ C : short",
         "why: line 2: can't read ||-o{ C : short"},
        {"why not an attribute", ER "A {\n  \"int\" id\n}",
         "why: line 3: can't read \"int\" id"},
        {"why nothing", ER,
         "why: nothing to draw"},
        {"what SQL says of a column", ER "USERS {\n    int id PK\n"
         "    varchar(255) email UK NOT NULL\n"
         "    varchar(100) name NOT NULL \"how to call them\"\n"
         "    timestamp created_at DEFAULT now(),\n    jsonb data DEFAULT '{}' \"all else\" FK\n"
         "    double precision height\n    timestamp with time zone seen NOT NULL;\n"
         "    string first string last\n    boolean default\n}",
         "TB\n0 table USERS\n    id | int | PK\n    email | varchar(255) | UK | NOT NULL\n"
         "    name | varchar(100) |  | NOT NULL, how to call them\n"
         "    created_at | timestamp |  | DEFAULT now()\n"
         "    data | jsonb | FK | DEFAULT '{}', all else\n    height | double precision\n"
         "    seen | timestamp with time zone |  | NOT NULL\n    first | string\n"
         "    last | string\n    default | boolean\n"},
        {"names that end in an o, and a capital one", ER "usuario ||--O{ pedido : hace\n"
         "usuario{\n    int id PK\n}\nvideo||--o{photo : has\nphoto{\n    int id\n}\n"
         "a o{--|| b : x",
         "TB\n0 table usuario\n    id | int | PK\n1 table pedido\n2 table video\n3 table photo\n"
         "    id | int\n4 table a\n5 table b\n0 ||--o{ 1 \"hace\"\n2 ||--o{ 3 \"has\"\n"
         "4 }o--|| 5 \"x\"\n"},
        {"names that are keywords", ER "title ||--o{ copy : has\nclass ||--|{ student : has\n"
         "style one to many dress : of\ndirection }o--|| title : is",
         "TB\n0 table title\n1 table copy\n2 table class\n3 table student\n4 table style\n"
         "5 table dress\n6 table direction\n0 ||--o{ 1 \"has\"\n2 ||--|{ 3 \"has\"\n"
         "4 ||--o{ 5 \"of\"\n6 }o--|| 0 \"is\"\n"},
        {"keys among what SQL says", ER "USERS {\n    int id PK NOT NULL\n"
         "    int org_id NOT NULL FK DEFAULT 5\n    int role_id FOREIGN KEY\n"
         "    int n PRIMARY KEY AUTO_INCREMENT\n    text t NOT NULL,\n"
         "    text ukk NOT PKX \"it is\"\n}",
         "TB\n0 table USERS\n    id | int | PK | NOT NULL\n"
         "    org_id | int | FK | NOT NULL, DEFAULT 5\n    role_id | int |  | FOREIGN KEY\n"
         "    n | int |  | PRIMARY KEY AUTO_INCREMENT\n    t | text |  | NOT NULL\n"
         "    ukk | text |  | NOT PKX, it is\n"},
        {"names that begin with an o, without how many", ER "customer -- order : places\n"
         "CUSTOMER -- ORDER : places\na ||-- offer : x\noffer --o{ b : x\nfoo||--||oo : x",
         "TB\n0 table customer\n1 table order\n2 table CUSTOMER\n3 table ORDER\n4 table a\n"
         "5 table offer\n6 table b\n7 table foo\n8 table oo\n0 -- 1 \"places\"\n"
         "2 -- 3 \"places\"\n4 ||-- 5 \"x\"\n5 --o{ 6 \"x\"\n7 ||--|| 8 \"x\"\n"},
        {"a title of words", ER "title One to Many Relationship\na ||--o{ b : x",
         "title \"One to Many Relationship\"\nTB\n0 table a\n1 table b\n0 ||--o{ 1 \"x\"\n"},
        {"a title of many", ER "title Many to Many\na ||--o{ b : x",
         "title \"Many to Many\"\nTB\n0 table a\n1 table b\n0 ||--o{ 1 \"x\"\n"},
        {"attributes with only blanks between", ER "USER { int id string name }",
         "TB\n0 table USER\n    id | int\n    name | string\n"},
        {"why an entity has no end", ER "CUSTOMER {\n  int id PK\nORDER {\n  int id PK\n}\n"
         "CUSTOMER ||--o{ ORDER : places",
         "why: line 2: no } for its {"},
        {"what begins with to", ER "accDescr { To show how customers place orders }\n"
         "USER ||--o{ TO_DO : has\nstyle TO_DO fill:#f9f\nclass TO_DO hot\n"
         "style TO_ADDRESS fill:#f9f",
         "TB\n0 table USER\n1 table TO_DO #c800c8\n0 ||--o{ 1 \"has\"\n"},
        {"a type with its size after a blank", ER "A {\n    character varying (255) name\n"
         "    int (11) id PK\n    decimal (10, 2) price second (3) other\n}",
         "TB\n0 table A\n    name | character varying (255)\n    id | int (11) | PK\n"
         "    price | decimal (10, 2)\n    other | second (3)\n"},
        {"why an entity has no end, without a blank", ER "CUSTOMER{\n  int id PK\nORDER{\n"
         "  int id PK\n}",
         "why: line 2: no } for its {"},
        {"why values in braces", ER "ORDER {\n  int id PK\n  enum status { active, inactive }\n"
         "}\nORDER ||--o{ ITEM : has",
         "why: line 4: can't read { active, inactive }"},
        {"why values in braces before the name", ER "ORDER {\n  enum {active,inactive} status\n}",
         "why: line 3: can't read {active,inactive} status"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "boxes: ", cases[i].name), dgparsed(&a, cases[i].src), cases[i].want);
    }

    static struct { Str name, src, want; } const names[] = {
        {"states", STATE "[*] --> a\na --> b : c\nb --> [*]\nstate c {\n  d\n}\n"
         "note right of a : x",
         "State diagram, 4 states: a, b, d, c"},
        {"states with lines", STATE "a : Its title\na : more",
         "State diagram, 1 state: Its title"},
        {"classes", CLASS "class A[\"Label\"] { +x int }\nA --> List~int~\nnote \"free\"",
         "Class diagram, 2 classes: Label, List<int>"},
        {"one class", CLASS "class A",
         "Class diagram, 1 class: A"},
        {"entities", "---\ntitle: Shop\n---\nerDiagram\nA ||--o{ B : has\nB { int id }",
         "Shop"},
        {"an entity's name for a reader", ER "accTitle: Given\nA",
         "Given"},
        {"only a start and an end", STATE "[*] --> [*]",
         "State diagram"},
    };
    for (iz i = 0; i < countof(names); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "boxes' name: ", names[i].name), dgnamed(&a, names[i].src), names[i].want);
    }
}

static void test_boxeslayout(Test *t)
{
    // By hand: a glyph is 6 wide, a title 12 high, a row, a note's line and a
    // link's text 10. A class or entity is its title and 8 more high, with 8
    // more for each part of rows, and 20 wider than its text, with 12 between
    // columns. A note is its text and 16 by 10, 20 from what it is about.
    static struct { Str name, src, want; } const cases[] = {
        {"a state with lines", STATE "a : A\na : one more\na : and a longer line",
         "124x50 any\n0 61,24 122x48"},
        {"start, bar and stop", STATE "state f <<fork>>\n[*] --> f\nf --> [*]",
         "62x106 any\n0 30,52 60x8\n1 30,8 16x16\n2 30,96 16x16\n1-0 30,16 30,48\n0-2 30,56 30,88"},
        {"a class alone", CLASS "class A",
         "32x22 any\n0 15,10 30x20"},
        {"sections", CLASS "class Shape {\n  <<abstract>>\n  +int sides\n  +area() float\n}",
         "112x68 any\n0 55,33 110x66"},
        {"only methods", CLASS "class A {\n  run()\n}",
         "52x40 any\n0 25,19 50x38"},
        {"marks run straight in", CLASS "A <|-- B\nA <|-- C",
         "87x74 any\n0 42,10 34x20\n1 15,62 30x20\n2 70,62 30x20\n"
         "0-1 34.1,20 34.1,32 34.1,33.3 33.8,34.6 33.5,35.8 33,36.9 32.4,38.1 31.6,39.1 21.4,52\n"
         "0-2 50.1,20 50.1,32 50.2,33.3 50.4,34.6 50.8,35.8 51.3,36.9 51.9,38 52.7,39.1 63.3,52"},
        {"texts at ends", CLASS "A \"1\" --> \"0..*\" B : has",
         "57x118 any\n0 21,10 30x20\n1 21,106 42x20\n"
         "0-1 21,20 21,96 at 21,58 first at 29,28 last at 41,88"},
        {"texts at ends, across", CLASS "direction LR\nA \"1\" --> \"0..*\" B : has",
         "162x32 any\n0 15,10 30x20\n1 145,10 30x20\n"
         "0-1 30,10 130,10 at 71,10 first at 36,20 last at 115,23"},
        {"its own, with texts", CLASS "A \"1\" --> \"many\" A",
         "70x51 any\n0 15,23 30x46\n0-0 30,2 59.5,2 62.1,2.2 64.2,2.9 65.9,4.1 67.1,5.8 67.8,7.9 "
         "68,10.5 68,36 67.8,38.4 67.1,40.4 66,42 64.4,43.1 62.4,43.8 60,44 30,44 first at 36,12 "
         "last at 45,31"},
        {"columns", ER "CAR {\n  string plate PK\n  int id PK, FK \"the first\"\n}",
         "214x50 any\n0 106,24 212x48"},
        {"two columns", ER "A {\n  int id\n  string name\n}",
         "94x50 any\n0 46,24 92x48"},
        {"a comment that wraps", ER "A {\n  int id \"a long comment that goes on for more than "
         "one line, as it says so much about it\"\n  int x\n}",
         "248x70 any\n0 123,34 246x68"},
        {"a relation", ER "A ||--o{ B : has",
         "32x114 any\n0 15,10 30x20\n1 15,102 30x20\n0-1 15,20 15,92 at 15,51"},
        {"a note on the right", STATE "a --> b\nnote right of a : text",
         "96x94 any\n0 17,15 34x30\n1 17,77 34x30\n0-1 17,30 17,62\nnote 54,5 94,25"},
        {"notes on both sides", STATE "a --> b\nnote right of a : text\nnote left of a : more\n"
         "note left of a : and more",
         "180x112 any\n0 101,24 34x30\n1 101,95 34x30\n0-1 101,39 101,80\nnote 138,14 178,34\n"
         "note 24,0 64,20\nnote 0,28 64,48"},
        {"notes, across", STATE "direction LR\na --> b\nnote right of a : after\n"
         "note left of a : before",
         "120x112 any\n0 26,55 34x30\n1 101,55 34x30\n0-1 43,55 84,55\nnote 3,90 49,110\n"
         "note 0,0 52,20"},
        {"a note past a loop", STATE "a --> a\nnote right of a : text",
         "116x32 any\n0 77,15 34x30\n0-0 94,9 108,9 109.8,9.2 111.3,9.7 112.5,10.5 113.3,11.7 "
         "113.8,13.2 114,15 114,15 113.8,16.8 113.3,18.3 112.5,19.5 111.3,20.3 109.8,20.8 108,21 "
         "94,21\nnote 0,5 40,25"},
        {"a note of a composite", STATE "state C {\n  c\n}\nnote left of C : text",
         "116x68 any\ngroup 0 60,0 114,66 title 84,4 6x10\n0 87,41 34x30\nnote 0,23 40,43"},
        {"regions", STATE "state C {\n  a --> b\n  --\n  c\n}",
         "156x150 any\ngroup 0 0,0 154,148 title 74,4 6x10\n"
         "group 1 10,26 64,138 title 37,30 0x0\ngroup 2 89,57 143,107 title 116,61 0x0\n"
         "0 37,51 34x30\n1 37,113 34x30\n2 116,82 34x30\n0-1 37,66 37,98"},
        {"a loop past a text at another's end", CLASS "A \"many of them\" --> B\n"
         "A --> A : one two three four five six seven eight nine ten",
         "296x85 any\n0 44,11 88x20\n1 44,73 30x20\n0-1 44,21 44,63 first at 85,29\n0-0 88,4 "
         "134,4 136.1,4.2 137.9,4.8 139.3,5.8 140.2,7.1 140.8,8.9 141,11 141,11 140.8,13.1 "
         "140.2,14.9 139.3,16.3 137.9,17.2 136.1,17.8 134,18 88,18 at 218,11"},
        {"a name as wide as the links ask for", CLASS "OrganizationRepositoryOfRepositories \"one and only one of them\" <-- A\n"
         "OrganizationRepositoryOfRepositories \"one and only one of them\" <-- B\n"
         "OrganizationRepositoryOfRepositories \"one and only one of them\" <-- C",
         "292x84 any\n0 145,10 290x20\n1 90,72 30x20\n2 145,72 30x20\n3 200,72 30x20\n0-1 8,20 "
         "8,46 8.1,47.2 8.4,48.3 9,49.1 9.8,49.8 10.8,50.3 12,50.5 99,62 first at 52,33\n0-2 "
         "104,20 104,46 104.1,47.3 104.4,48.3 105,49.3 105.7,50.1 106.7,50.7 107.8,51.1 145,62 "
         "first at 148,33\n0-3 284,20 284,46 283.9,47.2 283.6,48.3 283,49.1 282.2,49.8 "
         "281.2,50.2 280,50.5 191,62 first at 240,33"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "boxes laid out: ", cases[i].name), flowlaid(&a, cases[i].src, 0, 1), cases[i].want);
    }
}

static void test_boxesscene(Test *t)
{
    static struct { Str name, src, want; } const cases[] = {
        {"a state with lines, and its note", STATE "a : A\na : more\nnote right of a : text",
         "chart 106x40 plot 0,0 106,40 any\nname \"State diagram, 1 state: A\"\n"
         "seg 65,20 45,20 w1.2 dash4 dim\nrect 1,1 45,39 r7 dim@0.12\nrect 1,1 45,39 r7 w1 dim\n"
         "text 23,11 \"A\" text center middle text\nseg 1,21 45,21 w1 dim\n"
         "text 11,30 \"more\" small left middle text\nrect 65,10 105,30 r2 #c8a000@0.18\n"
         "rect 65,10 105,30 r2 w1 hue#c8a000\ntext 85,20 \"text\" small center middle text\n"},
        {"a choice, a bar and a stop", STATE "state c <<choice>>\nstate f <<fork>>\n[*] --> c\n"
         "c --> f : yes\nf --> [*]",
         "chart 62x180 plot 0,0 62,180 any\nname \"State diagram\"\n"
         "poly 3 31,49 27,41 35,41 dim\npath 2 31,17 31,43 w1.2 dim\n"
         "poly 3 31,123 27,115 35,115 dim\npath 2 31,79 31,95 w1.2 dim\n"
         "path 2 31,107 31,117 w1.2 dim\npoly 3 31,163 27,155 35,155 dim\n"
         "path 2 31,131 31,157 w1.2 dim\npoly 4 31,49 48,64 31,79 14,64 dim@0.12\n"
         "poly 4 31,49 48,64 31,79 14,64 w1 dim\nrect 1,123 61,131 r2 dim\ncircle 31,9 r8 dim\n"
         "circle 31,171 r4 dim\ncircle 31,171 r8 w1 dim\n"
         "text 31,101 \"yes\" small center middle text\n"},
        {"a class", CLASS "class Shape {\n  <<abstract>>\n  +int sides\n  +area()* float\n"
         "  +make()$ Shape\n}",
         "chart 112x78 plot 0,0 112,78 any\nname \"Class diagram, 1 class: Shape\"\n"
         "rect 1,1 111,77 r2 dim@0.04\nrect 1,1 111,31 r2 dim@0.12\nrect 1,1 111,77 r2 w1 dim\n"
         "text 56,10 \"«abstract»\" small center middle dim\n"
         "text 56,21 \"Shape\" text center middle text\nseg 1,31 111,31 w1 dim\n"
         "text 11,40 \"+int sides\" small left middle text\nseg 1,49 111,49 w1 dim\n"
         "text 11,58 \"+area() : float\" slant left middle text\n"
         "text 11,68 \"+make() : Shape\" small left middle w1 text\n"},
        {"marks", CLASS "direction LR\nA <|-- B\nC *-- D\nE o.. F\nG <-- H\nI ()-- J",
         "chart 94x202 plot 0,0 94,202 any\n"
         "name \"Class diagram, 10 classes: A, B, C, D, E, F, G, H, I, J\"\n"
         "poly 3 31,11 43,4 43,18 w1.2 dim\npath 2 43,11 63,11 w1.2 dim\n"
         "poly 4 31,56 39,51 47,56 39,61 dim\npath 2 45,56 63,56 w1.2 dim\n"
         "poly 4 31,101 39,96 47,101 39,106 w1.2 dim\npath 2 47,101 63,101 w1.2 dash4 dim\n"
         "path 3 40,141 31,146 40,151 w1.2 dim\npath 2 31,146 63,146 w1.2 dim\n"
         "circle 35.5,191 r4.5 w1.2 dim\npath 2 40,191 63,191 w1.2 dim\n"
         "rect 1,1 31,21 r2 dim@0.12\nrect 1,1 31,21 r2 w1 dim\n"
         "text 16,11 \"A\" text center middle text\nrect 63,1 93,21 r2 dim@0.12\n"
         "rect 63,1 93,21 r2 w1 dim\ntext 78,11 \"B\" text center middle text\n"
         "rect 1,46 31,66 r2 dim@0.12\nrect 1,46 31,66 r2 w1 dim\n"
         "text 16,56 \"C\" text center middle text\nrect 63,46 93,66 r2 dim@0.12\n"
         "rect 63,46 93,66 r2 w1 dim\ntext 78,56 \"D\" text center middle text\n"
         "rect 1,91 31,111 r2 dim@0.12\nrect 1,91 31,111 r2 w1 dim\n"
         "text 16,101 \"E\" text center middle text\nrect 63,91 93,111 r2 dim@0.12\n"
         "rect 63,91 93,111 r2 w1 dim\ntext 78,101 \"F\" text center middle text\n"
         "rect 1,136 31,156 r2 dim@0.12\nrect 1,136 31,156 r2 w1 dim\n"
         "text 16,146 \"G\" text center middle text\nrect 63,136 93,156 r2 dim@0.12\n"
         "rect 63,136 93,156 r2 w1 dim\ntext 78,146 \"H\" text center middle text\n"
         "rect 1,181 31,201 r2 dim@0.12\nrect 1,181 31,201 r2 w1 dim\n"
         "text 16,191 \"I\" text center middle text\nrect 63,181 93,201 r2 dim@0.12\n"
         "rect 63,181 93,201 r2 w1 dim\ntext 78,191 \"J\" text center middle text\n"},
        {"marks at the other end", CLASS "direction LR\nA --|> B\nC --* D\nE --o F\nG ..> H\n"
         "I --() J",
         "chart 94x202 plot 0,0 94,202 any\n"
         "name \"Class diagram, 10 classes: A, B, C, D, E, F, G, H, I, J\"\n"
         "poly 3 63,11 51,18 51,4 w1.2 dim\npath 2 31,11 51,11 w1.2 dim\n"
         "poly 4 63,56 55,61 47,56 55,51 dim\npath 2 31,56 49,56 w1.2 dim\n"
         "poly 4 63,101 55,106 47,101 55,96 w1.2 dim\npath 2 31,101 47,101 w1.2 dim\n"
         "path 3 54,151 63,146 54,141 w1.2 dim\npath 2 31,146 63,146 w1.2 dash4 dim\n"
         "circle 58.5,191 r4.5 w1.2 dim\npath 2 31,191 54,191 w1.2 dim\n"
         "rect 1,1 31,21 r2 dim@0.12\nrect 1,1 31,21 r2 w1 dim\n"
         "text 16,11 \"A\" text center middle text\nrect 63,1 93,21 r2 dim@0.12\n"
         "rect 63,1 93,21 r2 w1 dim\ntext 78,11 \"B\" text center middle text\n"
         "rect 1,46 31,66 r2 dim@0.12\nrect 1,46 31,66 r2 w1 dim\n"
         "text 16,56 \"C\" text center middle text\nrect 63,46 93,66 r2 dim@0.12\n"
         "rect 63,46 93,66 r2 w1 dim\ntext 78,56 \"D\" text center middle text\n"
         "rect 1,91 31,111 r2 dim@0.12\nrect 1,91 31,111 r2 w1 dim\n"
         "text 16,101 \"E\" text center middle text\nrect 63,91 93,111 r2 dim@0.12\n"
         "rect 63,91 93,111 r2 w1 dim\ntext 78,101 \"F\" text center middle text\n"
         "rect 1,136 31,156 r2 dim@0.12\nrect 1,136 31,156 r2 w1 dim\n"
         "text 16,146 \"G\" text center middle text\nrect 63,136 93,156 r2 dim@0.12\n"
         "rect 63,136 93,156 r2 w1 dim\ntext 78,146 \"H\" text center middle text\n"
         "rect 1,181 31,201 r2 dim@0.12\nrect 1,181 31,201 r2 w1 dim\n"
         "text 16,191 \"I\" text center middle text\nrect 63,181 93,201 r2 dim@0.12\n"
         "rect 63,181 93,201 r2 w1 dim\ntext 78,191 \"J\" text center middle text\n"},
        {"texts at ends", CLASS "A \"1\" --> \"*\" B : has",
         "chart 33x118 plot 0,0 33,118 any\nname \"Class diagram, 2 classes: A, B\"\n"
         "path 3 11,88 16,97 21,88 w1.2 dim\npath 2 16,21 16,53 w1.2 dim\n"
         "path 2 16,65 16,97 w1.2 dim\nrect 1,1 31,21 r2 dim@0.12\nrect 1,1 31,21 r2 w1 dim\n"
         "text 16,11 \"A\" text center middle text\nrect 1,97 31,117 r2 dim@0.12\n"
         "rect 1,97 31,117 r2 w1 dim\ntext 16,107 \"B\" text center middle text\n"
         "text 16,59 \"has\" small center middle text\n"
         "text 24,29 \"1\" small center middle text\ntext 27,89 \"*\" small center middle text\n"},
        {"looks", CLASS "class A:::hot {\n  +x int\n}\nclassDef hot fill:#f00,stroke-width:3px\n"
         "note for A \"text\"",
         "chart 118x40 plot 0,0 118,40 any\nname \"Class diagram, 1 class: A\"\n"
         "seg 77,20 57,20 w1.2 dash4 dim\nrect 1,1 57,39 r2 #c80000@0.05\n"
         "rect 1,1 57,21 r2 #c80000@0.18\nrect 1,1 57,39 r2 w2.4 hue#c80000\n"
         "text 29,11 \"A\" text center middle text\nseg 1,21 57,21 w1 hue#c80000\n"
         "text 11,30 \"+x int\" small left middle text\nrect 77,10 117,30 r2 #c8a000@0.18\n"
         "rect 77,10 117,30 r2 w1 hue#c8a000\ntext 97,20 \"text\" small center middle text\n"},
        {"an entity", ER "CAR {\n  string plate PK\n  int id FK \"one\"\n}",
         "chart 154x50 plot 0,0 154,50 any\nname \"Entity relationship diagram, 1 entity: CAR\"\n"
         "rect 1,1 153,49 r2 dim@0.04\nrect 1,1 153,21 r2 dim@0.12\nrect 1,1 153,49 r2 w1 dim\n"
         "text 77,11 \"CAR\" text center middle text\nseg 1,21 153,21 w1 dim\n"
         "text 11,30 \"plate\" small left middle text\n"
         "text 53,30 \"string\" small left middle dim\ntext 101,30 \"PK\" small left middle dim\n"
         "text 11,40 \"id\" small left middle text\ntext 53,40 \"int\" small left middle dim\n"
         "text 101,40 \"FK\" small left middle dim\ntext 125,40 \"one\" small left middle dim\n"},
        {"marks", ER "direction LR\nA ||--o{ B : x\nC }|..|| D : \"\"\nE |o--}| F : \"\"\n"
         "G }o--o| H : \"\"",
         "chart 136x157 plot 0,0 136,157 any\n"
         "name \"Entity relationship diagram, 8 entities: A, B, C, D, E, F, G, H\"\n"
         "seg 36,5 36,17 w1.2 dim\nseg 40,5 40,17 w1.2 dim\nseg 105,17 94,11 w1.2 dim\n"
         "seg 105,5 94,11 w1.2 dim\ncircle 90,11 r4 w1.2 dim\nseg 94,11 105,11 w1.2 dim\n"
         "path 2 31,11 57,11 w1.2 dim\npath 2 69,11 86,11 w1.2 dim\nseg 31,50 42,56 w1.2 dim\n"
         "seg 31,62 42,56 w1.2 dim\nseg 45,50 45,62 w1.2 dim\nseg 65,62 65,50 w1.2 dim\n"
         "seg 61,62 61,50 w1.2 dim\npath 2 31,56 70,56 w1.2 dash4 dim\n"
         "seg 36,95 36,107 w1.2 dim\ncircle 44,101 r4 w1.2 dim\nseg 40,101 31,101 w1.2 dim\n"
         "seg 78,107 67,101 w1.2 dim\nseg 78,95 67,101 w1.2 dim\nseg 64,107 64,95 w1.2 dim\n"
         "path 2 48,101 78,101 w1.2 dim\nseg 31,140 42,146 w1.2 dim\nseg 31,152 42,146 w1.2 dim\n"
         "circle 46,146 r4 w1.2 dim\nseg 42,146 31,146 w1.2 dim\nseg 78,152 78,140 w1.2 dim\n"
         "circle 70,146 r4 w1.2 dim\nseg 74,146 83,146 w1.2 dim\npath 2 50,146 66,146 w1.2 dim\n"
         "rect 1,1 31,21 r2 dim@0.12\nrect 1,1 31,21 r2 w1 dim\n"
         "text 16,11 \"A\" text center middle text\nrect 105,1 135,21 r2 dim@0.12\n"
         "rect 105,1 135,21 r2 w1 dim\ntext 120,11 \"B\" text center middle text\n"
         "rect 1,46 31,66 r2 dim@0.12\nrect 1,46 31,66 r2 w1 dim\n"
         "text 16,56 \"C\" text center middle text\nrect 70,46 100,66 r2 dim@0.12\n"
         "rect 70,46 100,66 r2 w1 dim\ntext 85,56 \"D\" text center middle text\n"
         "rect 1,91 31,111 r2 dim@0.12\nrect 1,91 31,111 r2 w1 dim\n"
         "text 16,101 \"E\" text center middle text\nrect 78,91 108,111 r2 dim@0.12\n"
         "rect 78,91 108,111 r2 w1 dim\ntext 93,101 \"F\" text center middle text\n"
         "rect 1,136 31,156 r2 dim@0.12\nrect 1,136 31,156 r2 w1 dim\n"
         "text 16,146 \"G\" text center middle text\nrect 83,136 113,156 r2 dim@0.12\n"
         "rect 83,136 113,156 r2 w1 dim\ntext 98,146 \"H\" text center middle text\n"
         "text 63,11 \"x\" small center middle text\n"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "boxes' scene: ", cases[i].name), dgscenestr(&a, cases[i].src, 0), cases[i].want);
    }
}

// Links with marks at their ends turn at levels of their own, but no two
// cross, and cross back.
static void test_boxesends(Test *t)
{
    static struct { Str name; i32 kind; } const kinds[] = {{"class", DGC_CLASS}, {"entity", DGC_ER}};
    for (iz i = 0; i < countof(kinds); i++) {
        i32 twice = 0;
        for (u64 seed = 0; seed < 300; seed++) {
            Arena        a   = t->perm;
            Arena        s   = carve(&a, 1<<26);
            Str          why = {};
            ChartMeasure m   = chartfixed();
            Diagram     *d   = diagramparse(&a, s, dgcsource(&a, kinds[i].kind, seed), &why);
            DgFont       f   = dgfont(&s, &m, 1, 1);
            Graph        g   = boxplan(&s, &f, d, 0).box.g;
            for (i32 k = 0; k < g.nlinks; k++) {
                for (i32 j = 0; j < k; j++) {
                    twice += grtmeet(g.links + k, g.links + j) > 1;
                }
            }
        }
        Arena a = t->perm;
        expect(t, concat(&a, kinds[i].name, " links that cross twice"), istr(&a, twice), "0");
    }
}

static void test_boxeslimits(Test *t)
{
    static struct { Str name, head, line; i32 n; Str end; b32 ok; } const cases[] = {
        {"states",              STATE,          "s",                   DG_BOXMAX,    {},  1},
        {"too many states",     STATE,          "s",                   DG_BOXMAX+1,  {},  0},
        {"transitions",         STATE,          "a --> b : ",          DG_LINKMAX,   {},  1},
        {"too many of them",    STATE,          "a --> b : ",          DG_LINKMAX+1, {},  0},
        {"composites",          STATE,          "x\nstate g {\n%%",    DG_GRPMAX,    "a", 1},
        {"composites by name",  STATE,          "state g {\na\n}\n%%", DG_LINKMAX,   {},  1},
        {"too many composites", STATE,          "state {\n%%",         DG_GRPMAX+1,  "a", 0},
        {"regions",             STATE "a {\n",  "--\ns",               DG_GRPMAX-2,  "}", 1},
        {"too many regions",    STATE "a {\n",  "--\ns",               DG_GRPMAX-1,  "}", 0},
        {"notes",               STATE,          "note right of a : ",  DG_BOXMAX,    {},  1},
        {"too many notes",      STATE,          "note right of a : ",  DG_BOXMAX+1,  {},  0},
        {"descriptions",        STATE,          "a : ",                DG_ROWSMAX+1, {},  1},
        {"too many in all",     STATE,          "a : ",                DG_ROWSMAX+2, {},  0},
        {"members",             CLASS,          "A : ",                DG_ROWSMAX,   {},  1},
        {"too many members",    CLASS,          "A : ",                DG_ROWSMAX+1, {},  0},
        {"notes for classes",   CLASS,          "note for A \"x\"\n%%", DG_BOXMAX+1, {},  0},
        {"attributes",          ER "a {\n",     "x",                   DG_ROWSMAX,   "}", 1},
        {"too many attributes", ER "a {\n",     "x",                   DG_ROWSMAX+1, "}", 0},
        {"entities",            ER,             "a ||--|| b",          DG_BOXMAX-1,  {},  1},
        {"too many entities",   ER,             "a ||--|| b",          DG_BOXMAX,    {},  0},
        {"a composite's lines", STATE "state a {\nb\n}\n",             "a : x",  DG_ROWSMAX,   {},  1},
        {"and empty ones",      STATE "state a {\nb\n}\n",             "a :\n%%", 3000,       {},  1},
        {"composites' lines",   STATE,          "state g {\nb\n}\ng : x\ng : y\ng : z\n%%", DG_LINKMAX, {}, 1},
        {"all of an attribute", ER "a {\n",     "x y PK \"c\"\n%%",   2000,         "}", 1},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena        a    = t->perm;
        Arena        s    = carve(&a, 1<<26);
        Str          name = concat(&a, "boxes' limit: ", cases[i].name);
        Str          why  = {};
        Str          big  = "too large to draw";
        ChartMeasure m    = chartfixed();
        Str          src  = flowmany(&a, cases[i].line, cases[i].n, cases[i].end, cases[i].head);
        Diagram     *d    = diagramparse(&a, s, src, &why);
        expect(t, name, why, cases[i].ok ? Str("") : big);
        ChartScene r = d ? diagramscene(&a, s, d, 700, 1, &m) : ChartScene{};
        expect(t, concat(&a, name, ", laid out"), !d || r.len || r.why==big ? Str("") : r.why, "");
    }

    // As many states as may be, all called State and a number
    {
        Arena a   = t->perm;
        Arena s   = carve(&a, 1<<26);
        Str   why = {};
        Buf   b(&a, 1<<14);
        print(&b, STATE);
        for (i64 i = 1; i < DG_BOXMAX; i++) {
            print(&b, "State ");
            print(&b, i);
            print(&b, " : x\nState ");
            print(&b, i);
            print(&b, " --> z\n");
        }
        Diagram *d = diagramparse(&a, s, finish(&b), &why);
        expect(t, "boxes' limit: State and a number", d ? istr(&a, d->nnodes) : why, istr(&a, DG_BOXMAX));
    }

    // Texts of all sorts, long ones and ones as long as the source may be,
    // which make some boxes higher than one may be (tall is 0)
    static struct { Str name, beg, end; b32 tall; } const texts[] = {
        {"state",       STATE "state \"",            "\" as a",              0},
        {"line",        STATE "a : a\na : ",         "",                     1},
        {"note",        STATE "note right of a : ",  "",                     0},
        {"composite",   STATE "state \"",            "\" as a {\nb\n}",      1},
        {"label",       CLASS "class A[\"",          "\"]",                  0},
        {"stereotype",  CLASS "class A\n<<",         ">> A",                 1},
        {"member",      CLASS "A : ",                "",                     1},
        {"cardinality", CLASS "A \"",                "\" --> B",             0},
        {"last",        CLASS "A --> \"",            "\" B",                 0},
        {"free note",   CLASS "note \"",             "\"",                   1},
        {"namespace",   CLASS "namespace N[\"",      "\"] {\nclass A\n}",    1},
        {"alias",       ER "a[\"",                   "\"]",                  0},
        {"type",        ER "a {\n",                  "x\n}",                 0},
        {"comment",     ER "a {\nint x \"",          "\"\n}",                0},
        {"role",        ER "a ||--|| b : ",          "",                     0},
    };
    for (i32 k = 0; k < 2*countof(texts); k++) {
        Arena a    = t->perm;
        i32   i    = k / 2;
        iz    size = k%2 ? DG_SRCMAX - 100 : 900;
        Buf   c(&a, 1<<14);
        print(&c, texts[i].beg);
        for (iz n = 0; n < size; n += 8) {
            print(&c, "wwwwwww ");
        }
        print(&c, texts[i].end);
        Str          many = finish(&c);
        Str          why  = {};
        ChartMeasure m    = chartfixed();
        Arena        room = carve(&a, 1<<26);
        Diagram     *d    = diagramparse(&a, room, many, &why);
        ChartScene   thin = d ? diagramscene(&a, room, d, 60, 1, &m) : ChartScene{};  // in many lines
        ChartScene   r    = d ? diagramscene(&a, room, d, 700, 1, &m) : ChartScene{};
        expect(t, concat(&a, k%2 ? Str("boxes' longest ") : Str("boxes' long "), texts[i].name),
               d ? r.why : why, k%2 && !texts[i].tall ? Str("too large to draw") : "");
        why = d ? thin.why : why;
        expect(t, concat(&a, "boxes' narrow ", texts[i].name), thin.len ? Str("too large to draw") : why,
               "too large to draw");
    }

    flowsmall(t, "state diagram", STATE "title x\n[*] --> a : t\na : b\na : c\nstate d {\ne\n--\nf\n}\nd --> [*]\n"
                                  "note left of a : n\nnote right of d : o\nclassDef g fill:#f00\nclass a g");
    flowsmall(t, "states read twice", STATE "State a : b\nState a : c\nd --> State a : t\nnote left of d : n");
    flowsmall(t, "class diagram", CLASS "title x\nclass A[\"L\"] {\n<<i>>\n+int x\n+f()* int\n}\nnamespace N.M {\n"
                                  "class B~T~\n}\nA \"1\" <|--o \"2\" B : t\nnote \"n\"\nnote for B \"o\"");
    flowsmall(t, "entities", ER "title x\na[\"L\"] {\nint x PK, FK \"c\"\nlong long y\n}\na ||--o{ b : t\nb }|..|{ b : u\n"
                             "classDef g fill:#f00\nclass a g");
}
