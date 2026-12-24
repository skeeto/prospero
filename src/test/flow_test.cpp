// Flowchart tests: each form of its source read as text (dgshow), each
// reason one isn't drawn for, where its boxes and links are (flowlaid),
// how it is made to fit, and scenes as printscene prints them. What holds
// of every scene is diagram_test.cpp's, on random flowcharts.

static void test_flowparse(Test *t)
{
    static struct { Str name, src, want; } const cases[] = {
        // Links
        {"links", "graph RL\nA --- B\nA --> B\nA === B\nA ==> B\nA -.- B\nA -.-> B\nA ~~~ B\n"
                  "A --o B\nA --x B",
         "RL\n0 [A]\n1 [B]\n0 -- 1\n0 --> 1\n0 == 1\n0 ==> 1\n0 -.- 1\n0 -.-> 1\n0 ~~~ 1\n0 --o 1\n"
         "0 --x 1\n"},
        {"heads at both ends",
         "graph TD\nA <--> B\nA o--o B\nA x--x B\nA <==> B\nA <-.-> B\nA x--> B\nA <-- B\nA <== B\n"
         "A o-- B",
         "TB\n0 [A]\n1 [B]\n0 <--> 1\n0 o--o 1\n0 x--x 1\n0 <==> 1\n0 <-.-> 1\n0 x--> 1\n0 <-- 1\n"
         "0 <== 1\n0 o-- 1\n"},
        {"longer links", "graph BT\nA ----> B\nA ---- B\nA ====> B\nA -...-> B\nA -..- B\n"
                         "A <----> B\nA ---o B\nA ------> B\nA <--- B",
         "BT\n0 [A]\n1 [B]\n0 -->*3 1\n0 --*2 1\n0 ==>*3 1\n0 -.->*3 1\n0 -.-*2 1\n0 <-->*3 1\n"
         "0 --o*2 1\n0 -->*5 1\n0 <--*2 1\n"},
        {"text in links", "graph TD\nA -- one --> B\nA -- two --- B\nA == three ==> B\n"
                          "A -. four .-> B\nA -. five .- B\nA <-- six --> B\nA x-- seven --x B\n"
                          "A == eight ==== B\nA -- nine ----> B",
         "TB\n0 [A]\n1 [B]\n0 --> 1 \"one\"\n0 -- 1 \"two\"\n0 ==> 1 \"three\"\n0 -.-> 1 \"four\"\n"
         "0 -.- 1 \"five\"\n0 <--> 1 \"six\"\n0 x--x 1 \"seven\"\n0 ==*2 1 \"eight\"\n"
         "0 -->*3 1 \"nine\"\n"},
        {"text after links",
         "graph TD\nA -->|one| B\nA ---|two| B\nA --> |three| B\nA-->|four|B\nA-.->|five|B\n"
         "A==>|\"six | 6\"|B\nA -->| | B",
         "TB\n0 [A]\n1 [B]\n0 --> 1 \"one\"\n0 -- 1 \"two\"\n0 --> 1 \"three\"\n0 --> 1 \"four\"\n"
         "0 -.-> 1 \"five\"\n0 ==> 1 \"six | 6\"\n0 --> 1\n"},
        {"text in quotes", "graph TD\nA -- \"yes: no --> x\" --> B\n"
                           "A -->|\"with (parens) [and] {more}\"| B\nA -. \"v1.2 .-> 2\" .-> B\n"
                           "A -- \"a\"b\" --> B",
         "TB\n0 [A]\n1 [B]\n0 --> 1 \"yes: no --> x\"\n0 --> 1 \"with (parens) [and] {more}\"\n"
         "0 -.-> 1 \"v1.2 .-> 2\"\n0 --> 1 \"\"a\"b\"\"\n"},
        {"text without spaces",
         "graph TD\nA--text-->B\nA--ok-->B\nA--xyz-->B\nA==sure==>B\nA-.maybe.->B\nA-.v1.2.->B\n"
         "A--non-zero-->B\nA--.5-->B\nA--<b>bold</b>-->B",
         "TB\n0 [A]\n1 [B]\n0 --> 1 \"text\"\n0 --> 1 \"ok\"\n0 --> 1 \"xyz\"\n0 ==> 1 \"sure\"\n"
         "0 -.-> 1 \"maybe\"\n0 -.-> 1 \"v1.2\"\n0 --> 1 \"non-zero\"\n0 --> 1 \".5\"\n"
         "0 --> 1 \"bold\"\n"},
        {"text that ends in dots",
         "graph TD\nA -- Loading...--> B --> C\nA--a, b, etc.-->B-->C\nA--etc.--xB-->C\n"
         "A --Retry...--> B\nA -- a.. b ...--- B\nA == more...==> B\nA -. more... .-> B",
         "TB\n0 [A]\n1 [B]\n2 [C]\n0 --> 1 \"Loading...\"\n1 --> 2\n0 --> 1 \"a, b, etc.\"\n1 --> 2\n"
         "0 --x 1 \"etc.\"\n1 --> 2\n0 --> 1 \"Retry...\"\n0 -- 1 \"a.. b ...\"\n0 ==> 1 \"more...\"\n"
         "0 -.-> 1 \"more...\"\n"},
        {"names that end in dots", "graph TD\nInc.-->B\nInc...--x B.-.->C\nA.->B\nA..->B\nCo.---B",
         "TB\n0 [Inc.]\n1 [B]\n2 [Inc...]\n3 [B.]\n4 [C]\n5 [A]\n6 [Co.]\n"
         "0 --> 1\n2 --x 3\n3 -.-> 4\n5 -.-> 1\n5 -.->*2 1\n6 -- 1\n"},
        {"text that ends in dots, dotted", "graph TD\nA -- x.-.-> B\nA -- y..-> B\nA -. z... .-> B",
         "TB\n0 [A]\n1 [B]\n0 -.-> 1 \"x.\"\n0 -.->*2 1 \"y\"\n0 -.-> 1 \"z...\"\n"},
        {"text in longer links",
         "graph TD\nA -. one .-> B\nA -. two ..-> B\nA -. three ...-> B\nA -. four ..- B\nA ..-> B\n"
         "A == five ===> B",
         "TB\n0 [A]\n1 [B]\n0 -.-> 1 \"one\"\n0 -.->*2 1 \"two\"\n0 -.->*3 1 \"three\"\n"
         "0 -.-*2 1 \"four\"\n0 -.->*2 1\n0 ==>*2 1 \"five\"\n"},
        {"text with other marks",
         "graph TD\nA -- a -> b --> B\nA -- x=1, y==2 --> B\nA -- 1.5 .. 2 --> B\nA -- a - b ---> B\n"
         "A -- a ==> b --> B",
         "TB\n0 [A]\n1 [B]\n0 --> 1 \"a -> b\"\n0 --> 1 \"x=1, y==2\"\n0 --> 1 \"1.5 .. 2\"\n"
         "0 -->*2 1 \"a - b\"\n0 --> 1 \"a ==> b\"\n"},
        {"links with no spaces",
         "graph TD\nA-->B-->C\nA---B---C\nA--oB\nA--xB\nA---oB\nA---output\nA---xerox\nA---o_k\n"
         "A---xé\nA~~~B",
         "TB\n0 [A]\n1 [B]\n2 [C]\n3 [oB]\n4 [output]\n5 [xerox]\n6 [o_k]\n7 [xé]\n0 --> 1\n1 --> 2\n"
         "0 -- 1\n1 -- 2\n0 --o 1\n0 --x 1\n0 -- 3\n0 -- 4\n0 -- 5\n0 -- 6\n0 -- 7\n0 ~~~ 1\n"},
        {"chains and lists", "graph TD\nA & B --> C & D\nC --> E -.-> F & G ==> H",
         "TB\n0 [A]\n1 [B]\n2 [C]\n3 [D]\n4 [E]\n5 [F]\n6 [G]\n7 [H]\n0 --> 2\n0 --> 3\n1 --> 2\n"
         "1 --> 3\n2 --> 4\n4 -.-> 5\n4 -.-> 6\n5 ==> 7\n6 ==> 7\n"},
        {"links over lines",
         "graph TD\nA[Start]\n  --> B[Next]\n  --> C\nD -->\nE -->|x|\nF\nG --> H &\n  I\nx --> A\n"
         "x-->B",
         "TB\n0 [Start]\n1 [Next]\n2 [C]\n3 [D]\n4 [E]\n5 [F]\n6 [G]\n7 [H]\n8 [I]\n9 [x]\n0 --> 1\n"
         "1 --> 2\n3 --> 4\n4 --> 5 \"x\"\n6 --> 7\n6 --> 8\n9 --> 0\n9 --> 1\n"},
        {"links with ids", "graph TD\nA e1@--> B e2@==>|two| C\ne1@{ animate: true }\n"
                           "e2@{ curve: linear }",
         "TB\n0 [A]\n1 [B]\n2 [C]\n0 --> 1\n1 ==> 2 \"two\"\n"},
        {"links with ids, by letters", "graph TD\nA e1@x--x B\nA e2@o-- text --o B\nA\ne3@--> B",
         "TB\n0 [A]\n1 [B]\n0 x--x 1\n0 o--o 1 \"text\"\n0 --> 1\n"},
        {"dots in text", "graph TD\nA -- wait... --> B\nA--1...2-->B\nA -- b ..> C\nd...e --> A",
         "TB\n0 [A]\n1 [B]\n2 [C]\n3 [d...e]\n0 --> 1 \"wait...\"\n0 --> 1 \"1...2\"\n"
         "0 -.-> 2 \"b\"\n3 --> 0\n"},
        {"dashes for others",
         "graph TD\nA -> B\nA => B\nA <-> B\nA <- B\nA → B\nA ← B\nA ↔ B\nA ⇒ B\nA —> B\nA –> B\n"
         "A -.> B\nA ..> B",
         "TB\n0 [A]\n1 [B]\n0 --> 1\n0 ==> 1\n0 <--> 1\n0 <-- 1\n0 --> 1\n0 <-- 1\n0 <--> 1\n"
         "0 ==> 1\n0 --> 1\n0 --> 1\n0 -.-> 1\n0 -.-> 1\n"},
        {"text in odd links",
         "graph TD\nA -- yes -> B\nA --|no|--> B\nA --|maybe| B\nA -->|so|> B\nA -. x -> B\n"
         "A == y --> B\nA -- one -- B\nA == two == B\nA -. three -. B\nA -.x B\nA -.o B",
         "TB\n0 [A]\n1 [B]\n0 --> 1 \"yes\"\n0 --> 1 \"no\"\n0 -- 1 \"maybe\"\n0 --> 1 \"so\"\n"
         "0 -.-> 1 \"x\"\n0 ==> 1 \"y\"\n0 -- 1 \"one\"\n0 == 1 \"two\"\n0 -.- 1 \"three\"\n"
         "0 -.-x 1\n0 -.-o 1\n"},
        {"text after a colon",
         "graph TD\nA --> B: yes\nB --> C --> D : both\nA -->|no| C: yes\nE: some text\nF : more\n"
         "G:H --> I",
         "TB\n0 [A]\n1 [B]\n2 [C]\n3 [D]\n4 [some text]\n5 [more]\n6 [G:H]\n7 [I]\n0 --> 1 \"yes\"\n"
         "1 --> 2\n2 --> 3 \"both\"\n0 --> 2 \"no\"\n6 --> 7\n"},
        {"a comma for &", "graph TD\nA, B --> C, D",
         "TB\n0 [A]\n1 [B]\n2 [C]\n3 [D]\n0 --> 2\n0 --> 3\n1 --> 2\n1 --> 3\n"},
        {"text over lines", "graph TD\nA -->|one\ntwo| B\nA -->|\"three\nfour\"| B",
         "TB\n0 [A]\n1 [B]\n0 --> 1 \"one|two\"\n0 --> 1 \"three|four\"\n"},

        // Boxes
        {"shapes", "graph TB\nA[rect]\nB(round)\nC([stadium])\nD[[framed]]\nE[(cylinder)]\n"
                   "F((circle))\nG(((ring)))\nH{diamond}\nI{{hexagon}}\nJ[/right/]\nK[\\left\\]\n"
                   "L[/foot\\]\nM[\\head/]\nN>flag]\nO(-ends-)",
         "TB\n0 [rect]\n1 (round)\n2 ([stadium])\n3 [[framed]]\n4 [(cylinder)]\n5 ((circle))\n"
         "6 (((ring)))\n7 {diamond}\n8 {{hexagon}}\n9 [/right/]\n10 [\\left\\]\n11 [/foot\\]\n"
         "12 [\\head/]\n13 >flag]\n14 ([ends])\n"},
        {"shapes by name", "graph TB\n"
                           "A@{ shape: diamond, label: \"Is it?\" } --> B@{ shape: cyl, label: "
                           "\"DB\" }\nC@{ shape: rect }\nD@{ shape: text, label: \"note\" }\n"
                           "E@{ shape: fork }\nF@{ shape: sm-circ, label: \"x\" }\n"
                           "G@{ shape: stop }\nH@{ shape: manual-input, label: \"any other\" }\n"
                           "I@{ shape: 'hex' }\nJ@{ label: \"only this\" }\nK@{ shape: Diamond }",
         "TB\n0 {Is it?}\n1 [(DB)]\n2 [C]\n3 text note\n4 bar E\n5 dot x\n6 stop G\n7 [any other]\n"
         "8 {{I}}\n9 [only this]\n10 {K}\n0 --> 1\n"},
        {"shapes by name over lines",
         "graph TB\nA@{\n  shape: \"diamond\"\n  label: 'y, n: 1'\n}\nA --> B[b]@{ shape: rounded }\n"
         "C(c)@{ icon: \"x\" }",
         "TB\n0 {y, n: 1}\n1 (b)\n2 (c)\n0 --> 1\n"},
        {"text by name as YAML has it",
         "graph TB\nA@{ shape: rect, label: \"Say \\\"hi\\\" to } all\" }\n"
         "B@{ \"shape\": \"diam\", 'label': 'It''s, fine' } --> C@{ shape: diam # so\n}\n"
         "D@{ label: \"C:\\\\tmp\\\\\" }\nE@{ label: '', shape: hex }\n"
         "F@{ label: \"\\\"\n\" } --> --> G",
         "why: line 8: no box after the link"},
        {"text by name as YAML has it, read",
         "graph TB\nA@{ shape: rect, label: \"Say \\\"hi\\\" to } all\" }\n"
         "B@{ \"shape\": \"diam\", 'label': 'It''s, fine' } --> C@{ shape: diam # so\n}\n"
         "D@{ label: \"C:\\\\tmp\\\\\" }\nE@{ label: '', shape: hex }",
         "TB\n0 [Say \"hi\" to } all]\n1 {It's, fine}\n2 {C}\n3 [C:\\tmp\\]\n4 {{}}\n1 --> 2\n"},
        {"Markdown by name",
         "graph TB\nA@{ shape: rounded, label: \"**Bold** text_a *it*\" }\nB@{ label: **Bold** }\n"
         "C[\"**Not**\"]",
         "TB\n0 (Bold text_a it)\n1 [Bold]\n2 [**Not**]\n"},
        {"stars by name",
         "graph TB\nA@{ label: \"src/**/*.ts\" }\nB@{ label: \"Build\\n**esbuild**\" }\n"
         "C@{ label: \"**API**\\n*REST*\" }\nD@{ label: \"\xe6\xad\xa5\xef\xbc\x9a**\xe7\x82\xb9**\" }\n"
         "E@{ label: \"\xe6\xad\xa5_\xe7\x82\xb9_\" }\nF@{ label: \"**** a *b* ****\" }\n"
         "G@{ label: \"**\xe7\x82\xb9**\xe6\xad\xa5\" }\nH@{ label: \"_\xe7\x82\xb9_\xe6\xad\xa5\" }",
         "TB\n0 [src/**/*.ts]\n1 [Build|esbuild]\n2 [API|REST]\n3 [\xe6\xad\xa5\xef\xbc\x9a\xe7\x82\xb9]\n"
         "4 [\xe6\xad\xa5_\xe7\x82\xb9_]\n5 [**** a b ****]\n6 [\xe7\x82\xb9\xe6\xad\xa5]\n"
         "7 [_\xe7\x82\xb9_\xe6\xad\xa5]\n"},
        {"code and math by name",
         "graph TB\nA@{ label: \"Lint `*.ts` and `*.tsx`\" }\nB@{ label: \"*Edit* `__init__.py`\" }\n"
         "C@{ label: \"$$y_{i} = *w_{j}*$$ *x*\" }\nD@{ label: \"an open ` *is* $$ *text*\" }\n"
         "E@{ label: \"`*a` b*\" }\nF@{ label: \"`a` *b* `c`\" }",
         "TB\n0 [Lint `*.ts` and `*.tsx`]\n1 [Edit `__init__.py`]\n2 [$$y_{i} = *w_{j}*$$ x]\n"
         "3 [an open ` is $$ text]\n4 [`*a` b*]\n5 [`a` b `c`]\n"},
        {"commas by name",
         "graph TB\nA@{\n  shape: rect\n  label: Parse, validate, then store\n} --> B@{ label: a, shape: diam }\n"
         "C@{\n  label: x,\n  shape: hex\n}\nD@{ label: at http://a, http://b, \"shape\": hex}\nE@{ label: a,}",
         "TB\n0 [Parse, validate, then store]\n1 {a}\n2 {{x}}\n3 {{at http://a, http://b}}\n4 [a]\n0 --> 1\n"},
        {"text by name on lines below",
         "graph TB\nA@{\n  shape: rect\n  label: |\n    First line\n\n      second: line\n}\nB@{\n  label: >-\n"
         "    folded\n    text\n  shape: diam\n} --> C@{ label: |\n    one\n    two }\nD@{\n  label: |\n"
         "  shape: hex\n}\nE@{ label: \"|\"\n}",
         "TB\n0 [First line||second: line]\n1 {folded text}\n2 [one|two]\n3 {{}}\n4 [|]\n1 --> 2\n"},
        {"brackets in quotes",
         "graph TB\n"
         "A[\"quoted (x) [y] {z} | a\"] --> B(\"quoted )\") --> C{\"a } b\"} --> D[(\"db )]\")]\n"
         "E[/\"a\"/] --> F[/\"b\"\\] --> G>\"c ]\"] --> H[/\"d\"/]",
         "TB\n0 [quoted (x) [y] {z} | a]\n1 (quoted ))\n2 {a } b}\n3 [(db )])]\n4 [/a/]\n5 [/b\\]\n"
         "6 >c ]]\n7 [/d/]\n0 --> 1\n1 --> 2\n2 --> 3\n4 --> 5\n5 --> 6\n6 --> 7\n"},
        {"brackets without quotes",
         "graph TB\nA[y (z)]\nB[a [b] c]\nC(f(x))\nD{x > 0?}\nE([x (y)])\nF[(a (b))]\nG[(a) or (b)]\n"
         "H((+))\nI[/api/users]\nJ[/api/users/]\nK{{a} and {b}}\nL[f(x)[0]]\nM>a [b] c]\nN[x [y]",
         "TB\n0 [y (z)]\n1 [a [b] c]\n2 (f(x))\n3 {x > 0?}\n4 ([x (y)])\n5 [(a (b))]\n"
         "6 [(a) or (b)]\n7 ((+))\n8 [/api/users]\n9 [/api/users/]\n10 {{a} and {b}}\n11 [f(x)[0]]\n"
         "12 >a [b] c]\n13 [x [y]\n"},
        {"quotes in text", "graph TB\nA[say \"hi\" now]\nB[\"say \"hi\" now\"]\nC[\"it's\"]\n"
                           "D['single']\nE[\"\"]\nF[\" \"]\nG[]\nH[ ]",
         "TB\n0 [say \"hi\" now]\n1 [say \"hi\" now]\n2 [it's]\n3 [single]\n4 []\n5 []\n6 []\n7 []\n"},
        {"text over more lines",
         "graph TB\nA[\"line one\nline two\"] --> B[line\nthree]\nC[\"a<br/>b<br>c\\nd\"]",
         "TB\n0 [line one|line two]\n1 [line|three]\n2 [a|b|c|d]\n0 --> 1\n"},
        {"entities and tags",
         "graph TB\nA[\"#quot;hi#quot; #35; &amp; #9829;\"]\nB[\"<b>Bold</b><br><i>it</i>\"]\n"
         "C[a &lt; b]\nD[\"#1 & #2\"]",
         "TB\n0 [\"hi\" # & ♥]\n1 [Bold|it]\n2 [a < b]\n3 [#1 & #2]\n"},
        {"tags of lines", "graph TB\nA[\"<b>Orders</b><div>takes orders</div>\"]\n"
                          "B[\"<p>First</p><p>Second</p>\"]\nC[\"One<br/><div>two</div> three\"]\n"
                          "D[\"<div>x</div>\"]\nE[\"<p> alone\"]",
         "TB\n0 [Orders|takes orders]\n1 [First|Second]\n2 [One|two|three]\n3 [x]\n4 [<p> alone]\n"},
        {"tags as in a page",
         "graph TB\nA[\"<h3>Load</h3>reads the file\"]\nB[\"See <a href='https://example.com/a'>the docs</a>\"]\n"
         "C[\"<ul><li>one</li><li>two</li></ul>\"]\nD[\"above<hr/>below<HR>it\"]\n"
         "E[\"<img src='a.png' width='40'/> Picture\"]\nF[\"<table><tr><td>a</td><td>b</td></tr></table>\"]\n"
         "G[\"<del>old</del> <h7>x</h7> <hrx> <img>\"]",
         "TB\n0 [Load|reads the file]\n1 [See the docs]\n2 [one|two]\n3 [above|below|it]\n4 [Picture]\n"
         "5 [a|b]\n6 [old <h7>x</h7> <hrx> <img>]\n"},
        {"exponents",
         "graph TB\nA[\"10<sup>6</sup> rows\"]\nB[\"O(n<sup>2</sup>) worst\"]\n"
         "C[\"1<sup>st</sup> x<sup>-1</sup> 2<sup>n</sup> H<sub>2</sub>O<sup>*</sup>\"]\nD[\"<sup>2\"]\n"
         "E[\"a <sup>1</sup> note\"]\nF[\"<sup>14</sup>C\"]\nG[\"10<sup>\xe2\x88\x92" "6</sup> m<sup>&minus;1</sup>\"]",
         "TB\n0 [10^6 rows]\n1 [O(n^2) worst]\n2 [1st x^-1 2^n H2O*]\n3 [<sup>2]\n4 [a 1 note]\n"
         "5 [14C]\n6 [10^\xe2\x88\x92" "6 m^\xe2\x88\x92" "1]\n"},
        {"brackets by name", "graph TB\nA[f#lpar;x#rpar; #lbrack;0#rbrack; #lbrace;a#colon;b#rbrace;]\n"
                             "B[a #vert; b#semi; #num;1 &phi;&emsp;&Pi;]",
         "TB\n0 [f(x) [0] {a:b}]\n1 [a | b; #1 φ Π]\n"},
        {"markdown", "graph TB\nA[\"`**bold** and *it* text`\"] --> B[\"`plain`\"]",
         "TB\n0 [bold and it text]\n1 [plain]\n0 --> 1\n"},
        {"a semicolon in text", "graph TB\nA[\"a;b\"] --> B[c;d] ; C[x]; D[y];",
         "TB\n0 [a;b]\n1 [c;d]\n2 [x]\n3 [y]\n0 --> 1\n"},
        {"said again", "graph TB\nA --> B\nA[one] --> C\nB(two)\nA{three}",
         "TB\n0 {three}\n1 (two)\n2 [C]\n0 --> 1\n0 --> 2\n"},
        {"names", "graph TB\na.b --> c-d --> e_f --> g/h --> i:j\n1 --> 3a --> 4b\n"
                  "Ünïcode --> 日本語[テキスト]\n$x --> #y --> z! --> 50%\nR#amp;D --> 50%",
         "TB\n0 [a.b]\n1 [c-d]\n2 [e_f]\n3 [g/h]\n4 [i:j]\n5 [1]\n6 [3a]\n7 [4b]\n8 [Ünïcode]\n"
         "9 [テキスト]\n10 [$x]\n11 [#y]\n12 [z!]\n13 [50%]\n14 [R&D]\n0 --> 1\n1 --> 2\n2 --> 3\n"
         "3 --> 4\n5 --> 6\n6 --> 7\n8 --> 9\n10 --> 11\n11 --> 12\n12 --> 13\n14 --> 13\n"},
        {"other blanks", "graph TD\nA\xc2\xa0-->\xc2\xa0" "B\n\xe3\x80\x80" "B --> C",
         "TB\n0 [A]\n1 [B]\n2 [C]\n0 --> 1\n1 --> 2\n"},
        {"names of words", "graph TB\nMy box --> Your box\nMy box --> Third one[text]\n"
                           "\"In quotes\" --> \"More [of] it\"",
         "TB\n0 [My box]\n1 [Your box]\n2 [text]\n3 [In quotes]\n4 [More [of] it]\n0 --> 1\n0 --> 2\n"
         "3 --> 4\n"},
        {"no names", "graph TB\n[text] --> B\n(round) --> {really?}\n[text] --> C",
         "TB\n0 [text]\n1 [B]\n2 (round)\n3 {really?}\n4 [C]\n0 --> 1\n2 --> 3\n0 --> 4\n"},
        {"names like keywords",
         "graph TB\nA --> end\nend --> B\nEnd --> end1\nclass[Class] --> style[Style]\n"
         "click(Click me) --> title{T}\nclass --> direction\nsubgraph-x --> graph\nend2 --> title3\n"
         "title[Title]\ntitle3 --> A",
         "TB\n0 [A]\n1 [end]\n2 [B]\n3 [End]\n4 [end1]\n5 [Class]\n6 [Style]\n7 (Click me)\n8 [Title]\n"
         "9 [direction]\n10 [subgraph-x]\n11 [graph]\n12 [end2]\n13 [title3]\n0 --> 1\n1 --> 2\n"
         "3 --> 4\n5 --> 6\n7 --> 8\n5 --> 9\n10 --> 11\n12 --> 13\n13 --> 0\n"},

        {"names like keywords, with a class",
         "graph TB\nA --> title\ntitle:::x --> B\ntitle :::x --> C\nclassDef x fill:#f00",
         "TB\n0 [A]\n1 [title] #c80000\n2 [B]\n3 [C]\n0 --> 1\n1 --> 2\n1 --> 3\n"},

        // Groups
        {"groups", "graph TB\nsubgraph one\na1 --> a2\nend\nsubgraph two [Title two]\nb1\nend\n"
                   "subgraph three[\"Title (three)\"]\nc1\nend\nsubgraph \"Quoted title\"\nd1\nend\n"
                   "subgraph Several words here\ne1\nend\none --> two\nthree --> a2\n"
                   "Several words here --> \"Quoted title\"",
         "TB\ngroup 0 \"one\"\ngroup 1 \"Title two\"\ngroup 2 \"Title (three)\"\n"
         "group 3 \"Quoted title\"\ngroup 4 \"Several words here\"\n0 [a1] in 0\n1 [a2] in 0\n"
         "2 [b1] in 1\n3 [c1] in 2\n4 [d1] in 3\n5 [e1] in 4\n0 --> 1\n~0 --> ~1\n~2 --> 1\n"
         "~4 --> ~3\n"},
        {"a group's title over lines",
         "graph TB\nsubgraph \"One\ntwo\"\nA --> B\nend\nsubgraph \"Three\nfour\" :::hot\nC\nend",
         "TB\ngroup 0 \"One|two\"\ngroup 1 \"Three|four\"\n0 [A] in 0\n1 [B] in 0\n2 [C] in 1\n0 --> 1\n"},
        {"a group's quote left open", "graph TB\nsubgraph \"One\nA --> B\nend\nC[\"x\"]",
         "TB\ngroup 0 \"\"One\"\n0 [A] in 0\n1 [B] in 0\n2 [x]\n0 --> 1\n"},
        {"groups in groups",
         "flowchart LR\nsubgraph top\ndirection TB\nsubgraph b1\ndirection RL\ni1 --> f1\nend\n"
         "subgraph b2\ndirection BT\ni2 --> f2\nend\nend\nA --> top --> B\nb1 --> b2",
         "LR\ngroup 0 \"top\" TB\ngroup 1 \"b1\" in 0 RL\ngroup 2 \"b2\" in 0 BT\n0 [i1] in 1\n"
         "1 [f1] in 1\n2 [i2] in 2\n3 [f2] in 2\n4 [A]\n5 [B]\n0 --> 1\n2 --> 3\n4 --> ~0\n~0 --> 5\n"
         "~1 --> ~2\n"},
        {"whose a box is", "graph TB\nx --> y\nsubgraph outer\nA --> B\nsubgraph inner\nA --> C\n"
                           "end\ny\nend\nsubgraph other\nA --> D\nend",
         "TB\ngroup 0 \"outer\"\ngroup 1 \"inner\" in 0\ngroup 2 \"other\"\n0 [x]\n1 [y] in 0\n"
         "2 [A] in 1\n3 [B] in 0\n4 [C] in 1\n5 [D] in 2\n0 --> 1\n2 --> 3\n2 --> 4\n2 --> 5\n"},
        {"group titles", "graph TB\nsubgraph g (Title)\na\nend\nsubgraph h(\"Round\")\nb\nend\n"
                         "subgraph \"i\" [\"Both\"]\nc\nend\nsubgraph j [say (x) now]\nd\nend\n"
                         "subgraph\ne\nend\nsubgraph k [\" \"]\nf\nend\ni --> j\n"
                         "subgraph[No name]\nk1\nend\nsubgraph\"Close\"\nl1\nend\n"
                         "subgraph m [x] and [y]\nm1\nend\nsubgraph n o %% a note\nn1\nend",
         "TB\ngroup 0 \"g (Title)\"\ngroup 1 \"Round\"\ngroup 2 \"Both\"\ngroup 3 \"say (x) now\"\n"
         "group 4 \"\"\ngroup 5 \"\"\ngroup 6 \"No name\"\ngroup 7 \"Close\"\ngroup 8 \"m [x] and [y]\"\n"
         "group 9 \"n o\"\n0 [a] in 0\n1 [b] in 1\n2 [c] in 2\n3 [d] in 3\n4 [e] in 4\n5 [f] in 5\n"
         "6 [k1] in 6\n7 [l1] in 7\n8 [m1] in 8\n9 [n1] in 9\n~2 --> ~3\n"},
        {"empty groups", "graph TB\nsubgraph S\nend\nsubgraph T [Title]\nend\nsubgraph U\n"
                         "subgraph V\nend\nend\nS --> T\nstyle T fill:#f00",
         "TB\ngroup 0 \"U\"\n0 [S]\n1 [Title] #c80000\n2 [V] in 0\n0 --> 1\n"},
        {"groups listed in groups", "graph TB\nsubgraph a\nx\nend\nsubgraph b\na\ny\nend",
         "TB\ngroup 0 \"b\"\ngroup 1 \"a\" in 0\n0 [x] in 1\n1 [y] in 0\n"},
        {"groups in a link in a group", "graph TB\nsubgraph a\nx\nend\nsubgraph b\ny\nend\n"
                                        "subgraph c [C]\na --> b\nend\nsubgraph d\nc & e\nend\n"
                                        "subgraph e\nz\nend",
         "TB\ngroup 0 \"d\"\ngroup 1 \"e\" in 0\ngroup 2 \"C\" in 0\ngroup 3 \"a\" in 2\n"
         "group 4 \"b\" in 2\n0 [x] in 3\n1 [y] in 4\n2 [z] in 1\n~3 --> ~4\n"},
        {"a group in a link beside a box", "graph TB\nsubgraph a\nx --> b\nend\nsubgraph b\ny\nend",
         "TB\ngroup 0 \"a\"\ngroup 1 \"b\"\n0 [x] in 0\n1 [y] in 1\n0 --> ~1\n"},
        {"groups listed with more", "graph TB\nsubgraph a\nx\nend\nsubgraph b\ny\nend\n"
                                    "subgraph c\na:::hot\nb[B]\nz\nend\nclassDef hot fill:#f00",
         "TB\ngroup 0 \"c\"\ngroup 1 \"a\" in 0 #c80000\ngroup 2 \"b\" in 0\n0 [x] in 1\n"
         "1 [y] in 2\n2 [z] in 0\n"},
        {"groups in each other's links", "graph TB\nsubgraph a\nb --> x\nend\nsubgraph b\na --> y\nend",
         "TB\ngroup 0 \"a\"\ngroup 1 \"b\"\n0 [x] in 0\n1 [y] in 1\n~1 --> 0\n~0 --> 1\n"},
        {"a group listed twice", "graph TB\nsubgraph a\nx\nend\nsubgraph b\na\nend\nsubgraph c\na\nend",
         "TB\ngroup 0 \"b\"\ngroup 1 \"a\" in 0\n0 [x] in 1\n1 [c]\n"},
        {"groups listed in each other", "graph TB\nsubgraph a\nb\ny\nend\nsubgraph b\na\nx\nend",
         "TB\ngroup 0 \"b\"\ngroup 1 \"a\" in 0\n0 [y] in 1\n1 [x] in 0\n"},
        {"nothing else in one of them", "graph TB\nsubgraph a\nb\nend\nsubgraph b\na\nx\nend",
         "TB\ngroup 0 \"b\"\n0 [x] in 0\n1 [a] in 0\n"},
        {"a box named as its group", "graph TB\nsubgraph a\na --> b\nend\nc --> a\nsubgraph d\nd\nend",
         "TB\ngroup 0 \"a\"\ngroup 1 \"d\"\n0 [a] in 0\n1 [b] in 0\n2 [c]\n3 [d] in 1\n0 --> 1\n"
         "2 --> 0\n"},
        {"groups opened again",
         "graph TB\nsubgraph a [One]\nx\nend\nsubgraph a [Two]\ny\nend\nsubgraph b\nsubgraph a\nz\n"
         "end\nend",
         "TB\ngroup 0 \"One\"\ngroup 1 \"b\"\ngroup 2 \"a\" in 1\n0 [x] in 0\n1 [y] in 0\n"
         "2 [z] in 2\n"},
        {"no last end", "graph TB\nsubgraph a\nsubgraph b\nx\n",
         "TB\ngroup 0 \"a\"\ngroup 1 \"b\" in 0\n0 [x] in 1\n"},
        {"more after an end", "graph TB\nsubgraph a\nx\nend x --> y\nsubgraph b\nz\nend b, and more\n"
                              "subgraph c\nw\nend # c",
         "TB\ngroup 0 \"a\"\ngroup 1 \"b\"\ngroup 2 \"c\"\n0 [x] in 0\n1 [y]\n2 [z] in 1\n"
         "3 [w] in 2\n0 --> 1\n"},
        {"stray ends", "graph TB\nA\nend\nend\nB",
         "TB\n0 [A]\n1 [B]\n"},
        {"ways", "graph\nA --> B\nsubgraph g\ndirection LR\nC\nend",
         "TB\ngroup 0 \"g\" LR\n0 [A]\n1 [B]\n2 [C] in 0\n0 --> 1\n"},
        {"a way later", "graph\ndirection RL\nA --> B\ndirection LR",
         "RL\n0 [A]\n1 [B]\n0 --> 1\n"},
        {"direction as a name", "graph LR\ndirection --> A\ndirection XY --> B",
         "LR\n0 [direction]\n1 [A]\n2 [direction XY]\n3 [B]\n0 --> 1\n2 --> 3\n"},

        // Lines that aren't boxes
        {"comments", "graph TB\n%% a comment\nA --> B\n    %% another [\nB --> C %% trailing\n"
                     "D[\"100%% sure\"]\nE; %% more\n%%{init: {\n\"theme\": \"dark\"\n}}%%\nF\n"
                     "G[x]%% close\nH -->|y|%% and here\nI%%",
         "TB\n0 [A]\n1 [B]\n2 [C]\n3 [100%% sure]\n4 [E]\n5 [F]\n6 [x]\n7 [H]\n8 [I%%]\n0 --> 1\n"
         "1 --> 2\n7 --> 8 \"y\"\n"},
        {"comments after a statement",
         "graph TB\nA --> B\nclass A hot %% the hot one; or so\nstyle B fill:#f00 %% red; not so\n"
         "classDef hot fill:#0f0;%% green; for A\ndirection LR %% a; b c\nC: text %% more; words\n"
         "linkStyle 0 stroke:red %% a; b\nclick A \"x\" %% c; d\nsubgraph g h %% i; j\nD\nend %% g; h",
         "TB\ngroup 0 \"g h\"\n0 [A] #00c800\n1 [B] #c80000\n2 [text]\n3 [D] in 0\n0 --> 1\n"},
        {"no comment without a blank", "graph TB\nA: 50%% off\nB",
         "TB\n0 [50%% off]\n1 [B]\n"},
        {"directives before", "%%{init: {\"theme\": \"dark\"}}%%\n%% x\n\ngraph TB\nA",
         "TB\n0 [A]\n"},
        {"titles", "---\ntitle: My chart\nconfig:\n  theme: dark\n---\ngraph TB\ntitle Not this\nA",
         "title \"My chart\"\nTB\n0 [A]\n"},
        {"a title line", "graph TB\ntitle My chart\nA --> title --> B",
         "title \"My chart\"\nTB\n0 [A]\n1 [title]\n2 [B]\n0 --> 1\n1 --> 2\n"},
        {"another title line", "graph TB\ntitle: My \"chart\"\nA",
         "title \"My \"chart\"\"\nTB\n0 [A]\n"},
        {"clicks", "graph TB\nA --> B\nclick A \"https://example.com/a;b\" \"tip\" _blank\n"
                   "click B callback \"tip\"\nclick B href \"x\"\nB --> C",
         "TB\n0 [A]\n1 [B]\n2 [C]\n0 --> 1\n1 --> 2\n"},
        {"clicks on one line", "graph TD; A-->B; click A \"https://x.y/a;b\"; B-->C; click B open; C-->D",
         "TB\n0 [A]\n1 [B]\n2 [C]\n3 [D]\n0 --> 1\n1 --> 2\n2 --> 3\n"},
        {"one line", "flowchart LR;A-->B;B-->C;",
         "LR\n0 [A]\n1 [B]\n2 [C]\n0 --> 1\n1 --> 2\n"},
        {"on the first line", "graph LR A[x] --> B\nB --> C",
         "LR\n0 [x]\n1 [B]\n2 [C]\n0 --> 1\n1 --> 2\n"},
        {"the first word", "Flowchart lr\nA",
         "LR\n0 [A]\n"},
        {"another way", "graph top-down\nA --> B",
         "TB\n0 [A]\n1 [B]\n0 --> 1\n"},
        {"flowchart-elk", "flowchart-elk RL\nA",
         "RL\n0 [A]\n"},
        {"ways as marks", "graph >\nA",
         "LR\n0 [A]\n"},
        {"carriage returns", "graph TD\r\nA --> B\r\n\r\n\tB --> C\r\n",
         "TB\n0 [A]\n1 [B]\n2 [C]\n0 --> 1\n1 --> 2\n"},

        // Looks
        {"colors", "graph TD\nA & B & C & D & E --> F --> G\n"
                   "style A fill:#f9f,stroke:#333,stroke-width:4px\nstyle B fill:#eee,stroke:#00f\n"
                   "style C,D fill: rgb(255, 128, 0), color: #fff\nstyle E fill:white,stroke:black\n"
                   "style F fill:lightgreen,stroke-dasharray: 5 5,stroke-width:1px\n"
                   "style G background-color:#0ff,stroke-dasharray:0\nH\nstyle H background:#0f0",
         "TB\n0 [A] #c800c8 heavy\n1 [B] #0000c8\n2 [C] #c86400\n3 [D] #c86400\n4 [E]\n"
         "5 [F] #00c800 dashed\n6 [G] #00c8c8\n7 [H] #00c800\n0 --> 5\n1 --> 5\n2 --> 5\n"
         "3 --> 5\n4 --> 5\n5 --> 6\n"},
        // Pale ones as pages use them, and grays whose channels are as far apart
        {"alerts of a page",
         "graph TD\nA:::success --> B:::danger --> C:::warning --> D:::info\n"
         "classDef success fill:#d1e7dd,stroke:#badbcc\nclassDef danger fill:#f8d7da,stroke:#f5c2c7\n"
         "classDef warning fill:#fff3cd,stroke:#ffecb5\nclassDef info fill:#cff4fc,stroke:#b6effb",
         "TB\n0 [A] #00c86d\n1 [B] #c80014\n2 [C] #c89500\n3 [D] #00a5c8\n0 --> 1\n1 --> 2\n2 --> 3\n"},
        {"pale colors", "graph TD\nA\nB\nC\nD\nE\nF\nG\nH\nstyle A fill:#e8f5e9\n"
                        "style B fill:#e8eaf6,stroke:#333\nstyle C fill:#f0fdf4,stroke:#94a3b8\n"
                        "style D fill:#fef2f2\nstyle E fill:#f8f9fa,stroke:#82b366\n"
                        "style F fill:#795548\nstyle G fill:#e8f0ff,stroke:#f00\n"
                        "style H fill:#707898,stroke:#301818",
         "TB\n0 [A] #00c80f\n1 [B] #001dc8\n2 [C] #00c83e\n3 [D] #c80000\n4 [E] #49c800\n"
         "5 [F] #c83500\n6 [G] #c80000\n7 [H] #c80000\n"},
        {"muted colors",
         "graph TD\nA\nB\nC\nD\nE\nF\nstyle A fill:#d5e8d4,stroke:#333\nstyle B fill:#e1d5e7\n"
         "style C fill:#8d6e63,color:#fff\nstyle D fill:#588157\nstyle E fill:#b48ead\nstyle F fill:#5d4037",
         "TB\n0 [A] #0ac800\n1 [B] #8500c8\n2 [C] #c83400\n3 [D] #05c800\n4 [E] #c800a3\n5 [F] #c82f00\n"},
        {"warm grays", "graph TD\nA\nB\nC\nstyle A fill:#78716c\nstyle B fill:#a8a29e,stroke:#57534e\n"
                       "style C fill:#f5f5f4,stroke:#44403c",
         "TB\n0 [A]\n1 [B]\n2 [C]\n"},
        {"grays", "graph TD\nA\nB\nC\nD\nE\nF\nstyle A fill:#f3f4f6,stroke:#9ca3af\n"
                  "style B fill:#f6f8fa,stroke:#8c959f\nstyle C fill:#edf2f7,stroke:#cbd5e0\n"
                  "style D fill:#e2e8f0,stroke:#1e293b\nstyle E fill:#cfd8dc,stroke:#455a64\n"
                  "style F fill:#2c3e50,stroke:#111",
         "TB\n0 [A]\n1 [B]\n2 [C]\n3 [D]\n4 [E]\n5 [F]\n"},
        {"classes", "graph TD\nA:::hot --> B:::hot:::big\nC[text]:::cold\nclass A,D big\n"
                    "classDef hot fill:#f00\nclassDef cold,wet fill:#00f,stroke-dasharray:3\n"
                    "classDef big stroke-width:3px\nE:::wet,hot\nclass D none",
         "TB\n0 [A] #c80000 heavy\n1 [B] #c80000 heavy\n2 [text] #0000c8 dashed\n"
         "3 [E] #c80000 dashed\n0 --> 1\n"},
        {"classes after blanks", "graph TD\nA[Start] :::hot --> B[Next]\nA --> C :::hot\n"
                                 "subgraph g [G] :::hot\nD\nend\nclassDef hot fill:#f00",
         "TB\ngroup 0 \"G\" #c80000\n0 [Start] #c80000\n1 [Next]\n2 [C] #c80000\n3 [D] in 0\n"
         "0 --> 1\n0 --> 2\n"},
        {"which wins", "graph TD\nA:::one\nB:::one\nC:::one\n"
                       "classDef one fill:#f00,stroke-width:4px\nclassDef two fill:#0f0\n"
                       "classDef default fill:#00f,stroke-dasharray:2\nclass A two\n"
                       "style B fill:#ff0,stroke-width:1px\nD",
         "TB\n0 [A] #00c800 heavy dashed\n1 [B] #c8c800 dashed\n2 [C] #c80000 heavy dashed\n"
         "3 [D] #0000c8 dashed\n"},
        {"semicolons in styles",
         "graph TD\nA --> B;\nstyle A fill:#f00;stroke:#333;stroke-width:3px;\n"
         "classDef x fill:#0f0;\nclass B x;\nlinkStyle 0 stroke:#ff3,stroke-width:4px,color:red;\n"
         "style B fill:#0f0;C --> D\nstyle C fill:#00f;D:::x --> C",
         "TB\n0 [A] #c80000 heavy\n1 [B] #00c800\n2 [C] #0000c8\n3 [D] #00c800\n0 --> 1\n2 --> 3\n"
         "3 --> 2\n"},
        {"groups' looks", "graph TD\nsubgraph g:::hot\nA\nend\nsubgraph h [H]:::cold\nB\nend\n"
                          "style h stroke-width:3px\nclassDef hot fill:#fee\n"
                          "classDef cold fill:#eef,stroke-dasharray:4\nclassDef default fill:#0f0",
         "TB\ngroup 0 \"g\" #c80000\ngroup 1 \"H\" #0000c8 heavy dashed\n0 [A] in 0 #00c800\n"
         "1 [B] in 1 #00c800\n"},
        {"important", "graph TD\nA\nstyle A fill:#f00 !important,stroke:none",
         "TB\n0 [A] #c80000\n"},
        {"no color", "graph TD\nA\nB\nC\nstyle A fill:none\nstyle B fill:nonsense,stroke:#zzz\n"
                     "style C fill:#f00\nstyle C fill:transparent",
         "TB\n0 [A]\n1 [B]\n2 [C]\n"},

        // Reasons
        {"nothing", "graph TD\n",
         "why: nothing to draw"},
        {"nothing but a comment", "graph TD\n%% A --> B",
         "why: nothing to draw"},
        {"no box after", "graph TD\nA --> B\nA -->",
         "why: line 3: no box after the link"},
        {"no box after, lines on", "graph TD\nA --> B\nA -->\n\n%% that is all\n",
         "why: line 3: no box after the link"},
        {"no box after a link on the next line", "graph TD\nA\n--> \n--> C",
         "why: line 3: no box after the link"},
        {"no box after &, lines on", "graph TD\nA & \n\n",
         "why: line 2: no box after the link"},
        {"no box after but another line", "graph TD\nsubgraph x\nA -->\nend",
         "why: line 3: no box after the link"},
        {"no box before", "graph TD\n--> A",
         "why: line 2: no box before the link"},
        {"no box between", "graph TD\nA --> --> B",
         "why: line 2: no box after the link"},
        {"no box after &", "graph TD\nA &",
         "why: line 2: no box after the link"},
        {"two boxes", "graph TD\nA[Start] B[End]",
         "why: line 2: can't read B[End]"},
        {"words", "graph TD\nA --> B\nhello there world",
         "why: line 3: can't read hello there world"},
        {"an open bracket", "graph TD\nA --> B[one",
         "why: line 2: no ] after one"},
        {"an open bracket, later lines", "graph TD\nA(one\nB[two]\nC --> D",
         "why: line 2: no ) after one"},
        {"an open bracket, a box after", "graph TD\nA[one\nB[two]",
         "why: line 2: no ] after one"},
        {"an open bracket, quotes after", "graph TD\nA[one\nB(\"two]\")",
         "why: line 2: no ] after one"},
        {"an open bracket and quotes", "graph TD\nA[\"one\nB[\"two\"]",
         "why: line 2: no ] after \"one"},
        {"open quotes", "graph TD\n\"A --> B\nC[\"x\"]",
         "why: line 2: can't read \"A --> B"},
        {"an open brace", "graph TD\nA{one",
         "why: line 2: no } after one"},
        {"an open |", "graph TD\nA --> |no end B",
         "why: line 2: no | after no end B"},
        {"an open |, later lines", "graph TD\nA -->|one\nB --> C\nC -->|two| D",
         "why: line 2: no | after one"},
        {"two tildes", "graph TD\nA ~~ B",
         "why: line 2: can't read ~~ B"},
        {"a > alone", "graph TD\nA > B",
         "why: line 2: can't read > B"},
        {"after a directive", "%%{init: {\n\"theme\": \"dark\"\n}}%%\ngraph TD\n%%{init: {\n}}%%\nA -->",
         "why: line 7: no box after the link"},
        {"after a folded label", "graph TD\nA@{\n  label: >\n    one\n    two\n    three\n}\nB -->",
         "why: line 8: no box after the link"},
        {"an open @{", "graph TD\nA@{ shape: rect",
         "why: line 2: no } for its {"},
        {"an open quote in @{", "graph TD\nA@{ label: \"C:\\\" }\nB",
         "why: line 2: no } for its {"},
        {"a stray bracket", "graph TD\nA --> B]",
         "why: line 2: can't read ]"},
        {"into itself", "graph TD\nsubgraph a\nx\nend\na --> y\na --> x",
         "why: line 6: a link from a group to what is in it"},
        {"into itself, deeper", "graph TD\nsubgraph a\nsubgraph b\nx\nend\nend\nx --> a",
         "why: line 7: a link from a group to what is in it"},
        {"no class", "graph TD\nA\nclass A",
         "why: line 3: can't read class A"},
        {"no end of a description", "graph TD\naccDescr {\nabc",
         "why: line 2: no } for its {"},
        {"another kind of line", "graph TD\nA --> B\n+-----+\n| x |",
         "why: line 4: can't read | x |"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "flowchart ", cases[i].name), dgparsed(&a, cases[i].src), cases[i].want);
    }

    static struct { Str name, src, want; } const names[] = {
        {"few", "graph TD\nA[One] --> B[\"Two<br>lines\"]",
         "Flowchart, 2 boxes: One, Two lines"},
        {"one", "graph TD\nA",
         "Flowchart, 1 box: A"},
        {"title", "---\ntitle: The way\n---\ngraph TD\nA --> B",
         "The way"},
        {"accTitle", "graph TD\naccTitle: The name\naccDescr: What it says\nA --> B\ntitle x",
         "The name. What it says"},
        {"accTitle, no colon", "graph TD\naccTitle The name\naccDescr What it says\nA --> B",
         "The name. What it says"},
        {"brackets in text", "graph TD\nA[(a) or (b)]\nB{{a} and {b}}\nC[[x] y [z]]",
         "Flowchart, 3 boxes: (a) or (b), {a} and {b}, [x] y [z]"},
        {"accDescr block", "graph TD\naccDescr {\n  Two\n  lines\n}\nA --> B",
         "Flowchart, 2 boxes: A, B. Two lines"},
        {"many", "graph TD\nb0[Box number 0]\nb1[Box number 1]\nb2[Box number 2]\nb3[Box number 3]\n"
                 "b4[Box number 4]\nb5[Box number 5]\nb6[Box number 6]\nb7[Box number 7]\n"
                 "b8[Box number 8]\nb9[Box number 9]\nb10[Box number 10]\nb11[Box number 11]\n"
                 "b12[Box number 12]\nb13[Box number 13]",
         "Flowchart, 14 boxes: Box number 0, Box number 1, Box number 2, Box number 3, Box number 4, "
         "Box number 5, Box number 6, Box number 7, Box number 8, Box number 9, Box number 10, Box "
         "number 11, Box numbe…"},
    };
    for (iz i = 0; i < countof(names); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "flowchart name ", names[i].name), dgnamed(&a, names[i].src), names[i].want);
    }
}

// Source of n lines, each line with its number after it, between head and
// end.
static Str flowmany(Arena *a, Str line, i32 n, Str end = {}, Str head = "graph TD\n")
{
    Buf b(a, 1<<12);
    print(&b, head);
    for (i32 i = 0; i < n; i++) {
        print(&b, line);
        print(&b, (i64)i);
        putbyte(&b, '\n');
    }
    print(&b, end);
    return finish(&b);
}

// In too little room it has a reason, whichever allocation it is.
static void flowsmall(Test *t, Str name, Str src)
{
    Arena a    = t->perm;
    i32   whys = 0;
    name = concat(&a, name, " in little room");
    for (iz n = 0; n < 1<<12; n += 16) {
        Arena    p   = a;
        Arena    s1  = carve(&p, 1<<20);
        Arena    s2  = carve(&p, 1<<20);
        Arena    sm  = carve(&p, n);
        Str      why = {};
        Diagram *d   = diagramparse(&sm, s1, src, &why);
        whys += !d;
        if (!d && !(why=="too large to draw") && !(why=="too much data")) {
            expect(t, name, why, "too large to draw");
        }
        ChartMeasure m = chartfixed();
        ChartScene   r = {};
        r = d ? diagramscene(&sm, s2, d, 300, 1, &m) : r;
        if (d && !r.len && !(r.why=="too large to draw")) {
            expect(t, name, r.why, "too large to draw");
        }
    }
    expect(t, name, istr(&a, whys>8 && whys<200), "1");

    i32 parsed = 0;
    i32 drawn  = 0;
    for (iz n = 1<<8; n < 1<<21; n += n/4) {
        Arena    p   = a;
        Arena    s1  = carve(&p, 1<<20);
        Arena    s2  = carve(&p, n);
        Str      why = {};
        Diagram *d   = diagramparse(&p, s2, src, &why);
        parsed += !!d;
        if (!d) {
            expect(t, name, why, "too large to draw");
        }
        ChartMeasure m = chartfixed();
        ChartScene   r = diagramscene(&p, s2, diagramparse(&p, s1, src, &why), 300, 1, &m);
        if (!r.len) {
            expect(t, name, r.why, "too large to draw");
        }
        drawn += r.len > 0;
    }
    expect(t, name, istr(&a, parsed>4 && parsed<40 && drawn>4 && drawn<40), "1");
}

static void test_flowlimits(Test *t)
{
    Str large = "why: too large to draw";
    struct { Str name, line; i32 n; Str end; b32 ok; } cases[] = {
        {"boxes",            "b",               DG_BOXMAX,      {},         1},
        {"too many boxes",   "b",               DG_BOXMAX+1,    {},         0},
        {"links",            "a --> b",         DG_BOXMAX-1,    "a --> b0", 1},
        {"links of two",     "a --> b\n%%",     DG_LINKMAX,     {},         1},
        {"too many links",   "a --> b\n%%",     DG_LINKMAX+1,   {},         0},
        {"links of lists",   "a & b & c & d --> e & f & g & h & i\n%%", DG_LINKMAX/20, {}, 1},
        {"too many of them", "a & b & c & d --> e & f & g & h & i\n%%", DG_LINKMAX/20, "a --> b", 0},
        {"groups",           "subgraph g",      DG_GRPMAX,      "a",        1},
        {"too many groups",  "subgraph g",      DG_GRPMAX+1,    "a",        0},
        {"groups as boxes",  "subgraph g\nend\n%%", DG_GRPMAX,  "a",        1},
        {"groups known",     "g & h\nsubgraph g\nend\n%%", DG_GRPMAX, "h",  1},
        {"one group again",  "subgraph g\nend\n%%", 1,          "g --> h",  1},
        {"stray ends",       "end\nend\n%%",    2000,           "a",        1},
        {"classes",          "class a c",       2000,           "a",        1},
        {"ways on",          "a --> b\n%%",     1,              "a ---------------------------------- b", 1},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a   = t->perm;
        Str   got = dgparsed(&a, flowmany(&a, cases[i].line, cases[i].n, cases[i].end));
        Str   n   = concat(&a, "flowchart limit ", cases[i].name);
        expect(t, n, startswith(got, "why: ") ? got : Str("drawn"), cases[i].ok ? Str("drawn") : large);
    }

    // Boxes that are groups too are only counted in the end
    Arena a = t->perm;
    Buf   b(&a, 1<<14);
    print(&b, "graph TD\n");
    for (i32 i = 0; i < DG_BOXMAX; i++) {
        print(&b, "b");
        print(&b, (i64)i);
        print(&b, " --> g");
        print(&b, (i64)(i % (DG_GRPMAX - 1)));
        putbyte(&b, '\n');
    }
    print(&b, "subgraph all\n");
    for (i32 i = 0; i < DG_GRPMAX-1; i++) {
        print(&b, "subgraph g");
        print(&b, (i64)i);
        print(&b, "\nb");
        print(&b, (i64)(i + 200));
        print(&b, "\nend\n");
    }
    Str s = dgparsed(&a, finish(&b));
    expect(t, "flowchart limit boxes and groups", takehead(s, 3), "TB\n");
    expect(t, "flowchart limit boxes and groups last", cuthead(s, s.len-12), "\n499 --> ~5\n");

    a = t->perm;
    Str src = {alloc<u8>(&a, DG_SRCMAX+1), DG_SRCMAX+1};
    for (iz i = 0; i < src.len; i++) {
        src.data[i] = ' ';
    }
    Str head = "graph TD\nA";
    copybytes(src.data, head.data, head.len);
    expect(t, "flowchart limit bytes", dgparsed(&a, takehead(src, DG_SRCMAX)), "TB\n0 [A]\n");
    expect(t, "flowchart limit bytes over", dgparsed(&a, src), large);

    // The most of all at once is still drawn, if there is room for it, but
    // not a tangle that would take too long: each of one half of the boxes
    // with links to four of the other
    for (i32 tangle = 0; tangle < 2; tangle++) {
        a = t->perm;
        GrcGen gen = {1};
        Buf c(&a, 1<<14);
        print(&c, "graph TD\n");
        for (i32 i = 0; i < DG_LINKMAX; i++) {
            i32 half = DG_BOXMAX / 2;
            i32 k    = (i32)(i % DG_BOXMAX);
            i32 more = (i32)(i / DG_BOXMAX);
            print(&c, "b");
            print(&c, (i64)(tangle ? i%half : k/(2 + more)));
            print(&c, " --> b");
            print(&c, (i64)(tangle ? half + grcpick(&gen, half) : k));
            putbyte(&c, '\n');
        }
        Str          many = finish(&c);
        Str          why  = {};
        ChartMeasure m    = chartfixed();
        Arena        room = carve(&a, 1<<26);
        Diagram     *d    = diagramparse(&a, room, many, &why);
        ChartScene   r    = diagramscene(&a, room, d, 600, 1, &m);
        expect(t, "flowchart limit scene", r.len>DG_BOXMAX ? Str("drawn") : r.why,
               tangle ? Str("too large to draw") : "drawn");
        expect(t, "flowchart limit scene, no room", dgscenestr(&a, many, 600), "not drawn: too large to draw\n");
    }

    // Nor does it take long when all groups are in one another, each with a
    // flow of its own but for a link that leaves them all, the last. As
    // nothing here measures the time, else this just runs for long
    a = t->perm;
    Buf g(&a, 1<<14);
    print(&g, "graph TD\n");
    for (i32 i = 0; i < DG_GRPMAX; i++) {
        print(&g, "subgraph g");
        print(&g, (i64)i);
        print(&g, i&1 ? Str("\ndirection LR\n") : Str("\ndirection TB\n"));
    }
    for (i32 i = 0; i < DG_LINKMAX/6; i++) {
        print(&g, "a");
        print(&g, (i64)(i % 90));
        print(&g, " & b & c --> d");
        print(&g, (i64)(i % 80));
        print(&g, " & e\n");
    }
    for (i32 i = 0; i < DG_GRPMAX; i++) {
        print(&g, "end\n");
    }
    print(&g, "a0 --> out");
    Str          deep = finish(&g);
    Str          no   = {};
    ChartMeasure mg   = chartfixed();
    Arena        sg   = carve(&a, 1<<26);
    Diagram     *dg   = diagramparse(&a, sg, deep, &no);
    ChartScene   rg   = diagramscene(&a, sg, dg, 320, 1, &mg);
    expect(t, "flowchart limit nested groups", rg.len>DG_GRPMAX ? Str("drawn") : rg.why, "drawn");

    // Text that many links share is laid out for each: as much as may be
    // is, and any more is too much, however it is written
    static struct { Str beg, end; } const forms[] = {{" -->|", "| "}, {" -- ", " --> "}, {" --> ", ": "}};
    for (i32 k = 0; k < 2*countof(forms); k++) {
        a = t->perm;
        i32 form  = k / 2;
        i32 words = k%2 ? 2*DG_SRCMAX/144/8 + 1 : 2*DG_SRCMAX/144/8 - 1;
        Buf c(&a, 1<<14);
        print(&c, "graph TD\n");
        for (i32 part = 0; part < 3; part++) {
            print(&c, part==1 ? forms[form].beg : part==2 && form<2 ? forms[form].end : Str(""));
            b32 text = part == (form==2 ? 2 : 1);
            print(&c, part==2 && form==2 ? forms[form].end : Str(""));
            for (i32 i = 0; text && i<words; i++) {
                print(&c, "wwwwwww ");
            }
            for (i32 i = 0; !text && i<12; i++) {
                print(&c, i ? Str(" & ") : Str(""));
                print(&c, part ? Str("b") : Str("a"));
                print(&c, (i64)i);
            }
        }
        Str          many = finish(&c);
        Str          why  = {};
        ChartMeasure m    = chartfixed();
        Arena        room = carve(&a, 1<<26);
        Diagram     *d    = diagramparse(&a, room, many, &why);
        Str          name = concat(&a, "flowchart limit shared text ", istr(&a, k));
        expect(t, name, why, k%2 ? large.data ? cuthead(large, 5) : Str{} : Str{});
        ChartScene r = d ? diagramscene(&a, room, d, 700, 1, &m) : ChartScene{};
        expect(t, name, r.why, "");
    }

    // A text higher than anything may be: a box's, a group's or a link's,
    // each of words so long that few share a line
    static struct { Str name, beg, end, word; } const texts[] = {
        {"text",  "graph TD\nA[",          "]",          "wwwwwww "},
        {"title", "graph TD\nsubgraph g [", "]\na\nend", "wwwwwwwwwwwwwwwwwwwwwwwwww "},
        {"label", "graph TD\na -->|",      "| b",        "wwwwwwwwwwwwwwwwwwww "},
    };
    for (i32 k = 0; k < 2*countof(texts); k++) {
        a = t->perm;
        i32 i    = k / 2;
        iz  size = k%2 ? DG_SRCMAX - 100 : DG_SRCMAX/4;
        Buf c(&a, 1<<14);
        print(&c, texts[i].beg);
        for (iz n = 0; n < size; n += texts[i].word.len) {
            print(&c, texts[i].word);
        }
        print(&c, texts[i].end);
        Str          many = finish(&c);
        Str          why  = {};
        ChartMeasure m    = chartfixed();
        Arena        room = carve(&a, 1<<26);
        Diagram     *d    = diagramparse(&a, room, many, &why);
        ChartScene   r    = d ? diagramscene(&a, room, d, 0, 1, &m) : ChartScene{};
        Str          name = concat(&a, "flowchart limit a long ", texts[i].name);
        expect(t, name, d ? r.why : why, k%2 ? Str("too large to draw") : "");
    }

    flowsmall(t, "flowchart", "graph TD\ntitle x\nsubgraph g [G]\na:::c --> b\nend\nsubgraph h\nend\nd -->|t| g\n"
                              "classDef c fill:#f00\na --> d{e}");
}

// A box of each shape with links to and from others that have no more, in
// the second half some of them both ways: none cross, and their heads are
// over one another by a few units at most, all of them together.
static void test_flowhubs(Test *t)
{
    static Str const shapes[][2] = {
        {"[", "]"}, {"{", "}"}, {"[/", "/]"}, {"[\\", "/]"}, {"([", "])"}, {"{{", "}}"}, {"((", "))"},
        {">", "]"}, {"[(", ")]"},
    };
    static Str const dirs[] = {"TB\n", "LR\n", "BT\n", "RL\n"};
    for (i32 seed = 0; seed < 40*countof(shapes); seed++) {
        Arena  a     = t->perm;
        GrcGen gen   = {(u64)seed*0x9e3779b97f4a7c15u + 3};
        i32    shape = (i32)(seed % countof(shapes));
        b32    both  = seed >= 20*countof(shapes);
        i32    n     = 2 + grcpick(&gen, both ? 16 : 9);
        i32    words = 1 + grcpick(&gen, 4);
        Buf    b(&a, 1<<10);
        print(&b, "graph ");
        print(&b, dirs[grcpick(&gen, 4)]);
        print(&b, "h");
        print(&b, shapes[shape][0]);
        for (i32 i = 0; i < words; i++) {
            print(&b, i ? Str(" or so") : Str("Is it"));
        }
        print(&b, shapes[shape][1]);
        for (i32 i = 0; i < n; i++) {
            i32 way = grcpick(&gen, both ? 4 : 2);  // in, out, or in and out
            print(&b, way ? Str("\nh --> n") : Str("\nn"));
            print(&b, (i64)i);
            print(&b, way==1 ? Str("") : Str(" --> h"));
        }
        print(&b, !grcpick(&gen, 4) ? Str("\nh --> h\n") : !grcpick(&gen, 4) ? Str("\nh -->|again| h\n") : Str("\n"));
        Str          src  = finish(&b);
        Str          why  = {};
        ChartMeasure m    = chartfixed();
        Arena        s    = carve(&a, 1<<23);
        Diagram     *d    = diagramparse(&a, s, src, &why);
        DgFont       f    = dgfont(&a, &m, 1, 1);
        BoxLayout    l    = boxbest(&a, s, &f, d, 0);
        ChartScene   r    = diagramscene(&a, s, d, 0, 1, &m);
        GrtSums      sums = {};
        grtsum(&sums, &l.g);
        Str bad = grcheck(&a, &l.g);
        bad = bad.len ? bad : dgcheck(&a, &r, &m, 1);
        bad = bad.len ? bad : sums.cross>0 ? Str("links cross") :
              sums.heads>(both ? 5 : 2.5) ? Str("heads are over others") : Str("");
        expect(t, concat(&a, "flowchart hub: ", src), bad, "");
    }
}

// A flowchart laid out for a column so wide, or as it is for 0, in units:
// how large it is with its title, and what it took to fit; if all, then
// each group, box and link, by their middles, and where a text of theirs
// is: "0 17,15 34x30", "0-1 17,30 17,60 at 30,45".
static Str flowlaid(Arena *a, Str src, f32 width, b32 all)
{
    Arena        s   = carve(a, 1<<26);
    Str          why = {};
    ChartMeasure m   = chartfixed();
    Diagram     *d   = diagramparse(a, s, src, &why);
    if (!d) {
        return why;
    }
    DgFont    f = dgfont(&s, &m, 1, 1);
    DgPlan    p = boxplan(&s, &f, d, width);
    BoxLayout l = p.box;
    Buf       b(a, 1<<10);
    printscenef(&b, p.x1 - p.x0);
    putbyte(&b, 'x');
    printscenef(&b, p.y1 - p.y0);
    print(&b, p.any ? Str(" any") : Str(""));
    if (l.fit.wrap != 200) {
        print(&b, " wrap ");
        print(&b, (i64)l.fit.wrap);
    }
    if (l.fit.maxw) {
        print(&b, " rows of ");
        print(&b, (i64)l.fit.maxw);
    }
    print(&b, l.fit.turned ? Str(" turned") : Str(""));
    if (p.k < 1) {
        print(&b, " at ");
        print(&b, (i64)(100*p.k + 0.5f));
        putbyte(&b, 0x25);
    }
    for (i32 i = 0; i < p.title.n; i++) {
        print(&b, i ? Str("|") : Str("\ntitle "));
        print(&b, p.title.line[i]);
    }
    for (i32 i = 0; i<d->ngroups && all; i++) {
        GraphGroup g = l.g.groups[i];
        print(&b, "\ngroup ");
        print(&b, (i64)i);
        i32 v[] = {g.x0, g.y0, g.x1, g.y1, g.titlex, g.titley, g.titlew, g.titleh};
        Str sep[] = {" ", ",", " ", ",", " title ", ",", " ", "x"};
        for (i32 k = 0; k < countof(v); k++) {
            print(&b, sep[k]);
            print(&b, (i64)v[k]);
        }
    }
    for (i32 i = 0; i<d->nnodes && all; i++) {
        GraphNode n = l.g.nodes[i];
        putbyte(&b, '\n');
        i32 v[]   = {i, n.x, n.y, n.w, n.h};
        Str sep[] = {"", " ", ",", " ", "x"};
        for (i32 k = 0; k < countof(v); k++) {
            print(&b, sep[k]);
            print(&b, (i64)v[k]);
        }
    }
    for (i32 i = 0; i<d->nlinks && all; i++) {
        GraphLink g = l.g.links[i];
        putbyte(&b, '\n');
        dgshowend(&b, g.from);
        putbyte(&b, '-');
        dgshowend(&b, g.to);
        for (i32 k = 0; k < g.npts; k++) {
            putbyte(&b, ' ');
            printscenept(&b, g.pts[k].x, g.pts[k].y);
        }
        if (l.links[i].n) {
            print(&b, " at ");
            printscenept(&b, (f32)g.labelx, (f32)g.labely);
        }
        for (i32 k = 2*i; k < 2*i+2; k++) {
            if (l.tails[k].n) {
                print(&b, k&1 ? Str(" last at ") : Str(" first at "));
                printscenept(&b, l.tailat[k].x, l.tailat[k].y);
            }
        }
    }
    for (i32 i = 0; i<d->nnotes && all; i++) {
        DgBox n = l.noteat[i];
        print(&b, "\nnote ");
        printscenept(&b, n.x0, n.y0);
        putbyte(&b, ' ');
        printscenept(&b, n.x1, n.y1);
    }
    return finish(&b);
}

static void test_flowlayout(Test *t)
{
    // By hand: a glyph is 6 wide, a box's line 12 high and a link's or group's 10;
    // a box is its text and 24 by 14 more, 34 by 30 at least; 32 are between
    // ranks, 25 between boxes in one, and a margin of 1 around it all
    static struct { Str name, src; f32 width; b32 all; Str want; } const cases[] = {
        {"a box", "graph TD\nA", 0, 1,
         "36x32 any\n0 17,15 34x30"},
        {"down", "graph TD\nA --> B", 0, 1,
         "36x94 any\n0 17,15 34x30\n1 17,77 34x30\n0-1 17,30 17,62"},
        {"up", "graph BT\nA --> B", 0, 1,
         "36x94 any\n0 17,77 34x30\n1 17,15 34x30\n0-1 17,62 17,30"},
        {"right", "graph LR\nA --> B", 0, 1,
         "102x32 any\n0 17,15 34x30\n1 83,15 34x30\n0-1 34,15 66,15"},
        {"left", "graph RL\nA --> B", 0, 1,
         "102x32 any\n0 83,15 34x30\n1 17,15 34x30\n0-1 66,15 34,15"},
        {"a label", "graph TD\nA -->|yes| B", 0, 1,
         "36x106 any\n0 17,15 34x30\n1 17,89 34x30\n0-1 17,30 17,74 at 17,52"},
        {"a label beside", "graph LR\nA -->|yes| B", 0, 1,
         "128x32 any\n0 17,15 34x30\n1 109,15 34x30\n0-1 34,15 92,15 at 63,15"},
        {"a fork", "graph TD\nA --> B & C", 0, 1,
         "95x94 any\n0 46,15 34x30\n1 17,77 34x30\n2 76,77 34x30\n0-1 36.7,30 26.3,62\n"
         "0-2 55.6,30 66.4,62"},
        {"a group", "graph TD\nsubgraph g [Title]\nA\nend\nA --> B", 0, 1,
         "68x130 any\ngroup 0 0,0 66,66 title 18,4 30x10\n0 33,41 34x30\n1 33,113 34x30\n"
         "0-1 33,56 33,98"},
        {"a link to a group", "graph LR\nsubgraph g [Title]\nA\nend\nC --> g", 0, 1,
         "134x68 any\ngroup 0 66,0 132,66 title 84,4 30x10\n0 99,41 34x30\n1 17,33 34x30\n"
         "1-~0 34,33 66,33"},
        {"a longer link", "graph TD\nA ---> B", 0, 1,
         "36x126 any\n0 17,15 34x30\n1 17,109 34x30\n0-1 17,30 17,94"},
        {"back", "graph TD\nA --> B --> A", 0, 1,
         "36x94 any\n0 17,15 34x30\n1 17,77 34x30\n0-1 12,30 12,62\n1-0 22,62 22,30"},
        {"to itself", "graph TD\nA --> A", 0, 1,
         "56x32 any\n0 17,15 34x30\n"
         "0-0 34,9 48,9 49.8,9.2 51.3,9.7 52.5,10.5 53.3,11.7 53.8,13.2 54,15 54,15 53.8,16.8 "
         "53.3,18.3 52.5,19.5 51.3,20.3 49.8,20.8 48,21 34,21"},
        {"to itself, back", "graph TD\nA <-- A", 0, 1,
         "56x32 any\n0 17,15 34x30\n"
         "0-0 34,9 48,9 49.8,9.2 51.3,9.7 52.5,10.5 53.3,11.7 53.8,13.2 54,15 54,15 53.8,16.8 "
         "53.3,18.3 52.5,19.5 51.3,20.3 49.8,20.8 48,21 34,21"},
        {"twice", "graph TD\nA --> B\nA --> B", 0, 1,
         "36x94 any\n0 17,15 34x30\n1 17,77 34x30\n0-1 12,30 12,62\n0-1 22,30 22,62"},
        {"a title", "---\ntitle: This title is a good deal wider than its box\n---\ngraph TD\nA", 0, 0,
         "188x64 any\ntitle This title is a good deal wider|than its box"},
        {"a title, room", "---\ntitle: This title is a good deal wider than its box\n---\ngraph TD\nA", 202, 0,
         "188x64 any\ntitle This title is a good deal wider|than its box"},
        {"a title, narrow", "---\ntitle: This title is a good deal wider than its box\n---\ngraph TD\nA", 102, 0,
         "92x76\ntitle This title is a|good deal wider|than its box"},
        {"a short title", "---\ntitle: Short\n---\ngraph TD\nA", 40, 0,
         "36x52 any\ntitle Short"},
        {"a title of one long word", "---\ntitle: Authentication\n---\ngraph TD\nA", 60, 0,
         "86x52 at 70%\ntitle Authentication"},
        {"a hidden link", "graph TD\nA ~~~|no text| B", 0, 1,
         "36x94 any\n0 17,15 34x30\n1 17,77 34x30\n0-1"},
        {"many hidden links", "graph TD\nA ~~~ a & b & c & d & e", 0, 1,
         "272x94 any\n0 135,15 34x30\n1 17,77 34x30\n2 76,77 34x30\n3 135,77 34x30\n4 194,77 "
         "34x30\n5 253,77 34x30\n0-1\n0-2\n0-3\n0-4\n0-5"},
        {"sizes", "graph LR\nA[Some text]\nB(Some text)\nC([Some text])\nD[[Some text]]\n"
                  "E[(Some text)]\nF((Some text))\nG(((Some text)))\nH{Some text}\nI{{Some text}}\n"
                  "J[/Some text/]\nK>Some text]\nL@{ shape: text, label: Some text }\n"
                  "M@{ shape: fork }\nN@{ shape: stop }", 0, 1,
         "94x887 any\n0 39,15 78x30\n1 39,70 78x30\n2 43,125 86x30\n3 46,180 92x30\n4 39,239 78x38\n"
         "5 39,322 78x78\n6 40,426 80x80\n7 39,515 78x48\n8 46,579 92x30\n9 46,634 92x30\n"
         "10 46,689 92x30\n11 39,744 78x30\n12 4,814 8x60\n13 8,877 16x16"},
        {"it fits", "graph TD\nA --> b0[Service 0] & b1[Service 1] & b2[Service 2] & b3[Service 3]", 600, 0,
         "389x94 any"},
        {"rows", "graph TD\n"
                 "A --> b0[Service 0] & b1[Service 1] & b2[Service 2] & b3[Service 3] & b4[Service "
                 "4] & b5[Service 5] & b6[Service 6] & b7[Service 7] & b8[Service 8] & b9[Service 9] "
                 "& b10[Service 10] & b11[Service 11]", 600, 0,
         "584x288 rows of 500"},
        {"rows, narrow", "graph TD\n"
                         "A --> b0[Service 0] & b1[Service 1] & b2[Service 2] & b3[Service 3] & "
                         "b4[Service 4] & b5[Service 5] & b6[Service 6] & b7[Service 7] & b8[Service "
                         "8] & b9[Service 9] & b10[Service 10] & b11[Service 11]", 300, 0,
         "357x528 rows of 280 at 84%"},
        {"rows, narrower", "graph TD\n"
                           "A --> b0[Service 0] & b1[Service 1] & b2[Service 2] & b3[Service 3] & "
                           "b4[Service 4] & b5[Service 5] & b6[Service 6] & b7[Service 7] & "
                           "b8[Service 8] & b9[Service 9] & b10[Service 10] & b11[Service 11]", 260, 0,
         "160x637 rows of 360 turned"},
        {"rows, the best of them", "graph TD\nA --> b0[S 0] & b1[S 1] & b2[S 2] & b3[S 3] & b4[S 4] & "
                                   "b5[S 5] & b6[S 6] & b7[S 7] & b8[S 8] & b9[S 9] & b10[S 10] & "
                                   "b11[S 11] & b12[S 12] & b13[S 13] & b14[S 14] & b15[S 15] & "
                                   "b16[S 16] & b17[S 17]", 300, 0,
         "124x967 rows of 360 turned"},
        {"wrapped", "graph TD\n"
                    "b0[A longer text that goes over several lines, number 0] --> b1[A longer text "
                    "that goes over several lines, number 1] --> b2[A longer text that goes over "
                    "several lines, number 2]\n"
                    "b0 --> c[Another longer text that goes over several lines] & d[And another "
                    "longer text that goes over several lines]", 420, 0,
         "358x320 rows of 360"},
        {"turned", "graph LR\n"
                   "b0[Step 0 of it] --> b1[Step 1 of it] --> b2[Step 2 of it] --> b3[Step 3 of it] "
                   "--> b4[Step 4 of it] --> b5[Step 5 of it] --> b6[Step 6 of it] --> b7[Step 7 of "
                   "it]", 500, 0,
         "98x466 rows of 360 turned"},
        {"not turned", "graph LR\n"
                       "b0[Step 0 of it] --> b1[Step 1 of it] --> b2[Step 2 of it] --> b3[Step 3 of "
                       "it]", 400, 0,
         "482x32 at 83%"},
        {"text narrower", "graph TD\n"
                          "A[A longer text of words that goes over several lines of its box] --> B", 170, 0,
         "122x126 wrap 130 rows of 360"},
        {"text narrower, along a row", "graph LR\nA[A text of words that goes on] --> B[And another one that does]", 340, 0,
         "250x40 wrap 130 rows of 360"},
        {"rows in a group its own way",
         "graph LR\nA --> g\nsubgraph g\ndirection TB\n"
         "B --> b0[Service 0] & b1[Service 1] & b2[Service 2] & b3[Service 3] & b4[Service 4] & "
         "b5[Service 5] & b6[Service 6] & b7[Service 7] & b8[Service 8] & b9[Service 9]\nend", 600, 0,
         "558x324 rows of 500"},
        {"smaller", "graph TD\nA[A text of words] --> B[Another of the same]\nC --> D\nE --> F\nG --> H",
         60, 0,
         "258x218 rows of 280 at 23%"},
        {"smaller, turned",
         "graph LR\n"
         "b0[Step number 0 of it all] --> b1[Step number 1 of it all] --> b2[Step number 2 of it "
         "all] --> b3[Step number 3 of it all] --> b4[Step number 4 of it all] --> b5[Step number 5 "
         "of it all]", 130, 0,
         "92x390 wrap 130 rows of 360 turned"},
        {"as wide as it is", "graph TD\nA --> b1 & b2", 121, 0,
         "99x94 any"},
        {"not quite", "graph TD\nA --> b1 & b2", 94, 0,
         "99x94 at 95%"},
        {"turned, groups too",
         "graph LR\nsubgraph g\ndirection TB\nA[Step 0] --> B[Step 1]\nend\nsubgraph h\n"
         "C[Step 2] --> D[Step 3]\nend\ng --> C\nD --> E[Step 4]", 200, 1,
         "174x290 rows of 360 turned\ngroup 0 0,0 172,66 title 83,4 6x10\ngroup 1 46,98 126,226 "
         "title 54,102 6x10\n0 40,41 60x30\n1 132,41 60x30\n2 86,139 60x30\n3 86,201 60x30\n4 "
         "86,273 60x30\n0-1 70,41 102,41\n2-3 86,154 86,186\n~0-2 86,66 86,124\n3-4 86,216 86,258"},
        {"a title that wraps",
         "---\ntitle: A title of so many words that it goes over the width of what it is about\n---\n"
         "graph LR\nA --> B --> C --> D", 0, 0,
         "234x64 any\ntitle A title of so many words that it goes|over the width of what it is about"},
        {"a title and little room",
         "---\ntitle: A title of so many words that it goes over the width of what it is about\n---\n"
         "graph LR\nA --> B --> C --> D", 100, 0,
         "98x286 rows of 360 turned\n"
         "title A title of so|many words that|it goes over the|width of what it|is about"},
        {"a group's title on one line",
         "graph LR\nsubgraph g [A title that is too long for the lines that text has]\n"
         "A[A box] --> B[A box] --> C[A box] --> D[A box] --> E[A box]\nend", 0, 0,
         "420x68 any"},
        {"a group's title",
         "graph TD\nsubgraph g [A title that is much too long for a line of its group and wraps]\nA\n"
         "end", 0, 1,
         "236x78 any\ngroup 0 0,0 234,76 title 18,4 198x20\n0 117,51 34x30"},
        {"a group's title, beside a link",
         "graph TD\nsubgraph g [Title]\nA[A box as wide as this]\nend\nB --> A", 0, 1,
         "172x130 any\ngroup 0 0,62 170,128 title 8,66 30x10\n0 85,103 150x30\n1 85,15 34x30\n"
         "1-0 85,30 85,88"},
        {"a group's title, no room beside a link",
         "graph TD\nsubgraph g [A longer title]\nA\nend\nB --> A", 0, 1,
         "122x130 any\ngroup 0 0,62 120,128 title 18,66 84x10\n0 60,103 34x30\n1 60,15 34x30\n"
         "1-0 60,30 60,88"},
        {"links over a border", "graph TD\nsubgraph g\nA\nC\nend\nB & D --> A", 0, 1,
         "135x130 any\ngroup 0 19,62 133,128 title 73,66 6x10\n0 46,103 34x30\n1 105,103 34x30\n"
         "2 17,15 34x30\n3 76,15 34x30\n2-0 23,30 40,88\n3-0 69.8,30 52.2,88"},
        {"links beside links",
         "graph LR\nA --> B\nA --> B\nA -->|x| B\nA -->|y| B", 0, 1,
         "116x63.3 any\n0 17,21 34x42\n1 97,21 34x42\n0-1 34,6 40,4.5 42,4 44,3.7 46,3.4 "
         "48.1,3.2 50.1,3 52.2,3 65.5,3 66.3,3 67.2,3.1 68,3.1 68.8,3.3 69.6,3.4 70.4,3.6 80,6\n"
         "0-1 34,16 80,16\n0-1 34,26 45.7,28.5 49.5,29.2 53.2,29.6 57,29.8 60.8,29.6 64.5,29.2 "
         "68.3,28.5 80,26 at 57,31\n0-1 34,36 41.8,44.4 43.2,45.9 44.7,47.3 46.3,48.6 48,49.8 "
         "49.7,51 51.5,52 51.5,52 53.3,52.8 55.2,53.3 57,53.5 58.8,53.3 60.7,52.8 62.5,52 "
         "63,51.7 64.6,50.8 66.2,49.7 67.7,48.6 69.2,47.4 70.5,46.2 71.9,44.8 80,36 at 57,55"},
        {"a group's title, no wider for it",
         "graph TD\nsubgraph g0 [longer words longer words It is so text ]\na\nb\nend\n"
         "a([A It is so x])\nb[/It is so text\\]", 250, 1,
         "268x78 wrap 130 rows of 360 at 93%\ngroup 0 0,0 266,76 title 76,4 114x20\n0 62,51 104x30\n"
         "1 197,51 116x30"},
        {"a group's title, more room",
         "graph LR\n"
         "subgraph g [A title that is much too long for a line of its group and wraps in it]\n"
         "A[A box] --> B[A box] --> C[A box] --> D[A box] --> E[A box]\nend", 0, 1,
         "420x78 any\ngroup 0 0,0 418,76 title 104,4 210x20\n0 37,51 54x30\n1 123,51 54x30\n"
         "2 209,51 54x30\n3 295,51 54x30\n4 381,51 54x30\n0-1 64,51 96,51\n1-2 150,51 182,51\n"
         "2-3 236,51 268,51\n3-4 322,51 354,51"},
        {"many links into one", "graph TD\na & b & c & d & e --> A", 0, 1,
         "272x94 any\n0 17,15 34x30\n1 76,15 34x30\n2 135,15 34x30\n3 194,15 34x30\n4 253,15 "
         "34x30\n5 135,77 52x30\n0-5 28,30 115,62\n1-5 87,30 125,62\n2-5 135,30 135,62\n3-5 "
         "183,30 145,62\n4-5 242,30 155,62"},
        {"many links, but not on a side", "graph TD\na & b & c --> A --> d & e & f\nA --> A & A\nd ~~~ A", 0, 0,
         "154x156 any"},
        {"many links into a circle", "graph TD\na & b & c & d & e & f --> A((A))", 0, 1,
         "331x126 any\n0 17,15 34x30\n1 76,15 34x30\n2 135,15 34x30\n3 194,15 34x30\n4 253,15 "
         "34x30\n5 312,15 34x30\n6 164,93 62x62\n0-6 28,30 139,74.8\n1-6 87,30 149,66\n2-6 "
         "144.3,30 159,62.5\n3-6 184.4,30 169,62.5\n4-6 242,30 179,66\n5-6 301,30 189,74.8"},
        {"many links into a circle, across", "graph LR\na & b & c & d & e & f --> A((A))", 0, 1,
         "130x307 any\n0 17,15 34x30\n1 17,70 34x30\n2 17,125 34x30\n3 17,180 34x30\n4 17,235 "
         "34x30\n5 17,290 34x30\n6 97,152 62x62\n0-6 34,24 78.8,127\n1-6 34,79 70,137\n2-6 "
         "34,134 66.5,147\n3-6 34,171 66.5,157\n4-6 34,226 70,167\n5-6 34,281 78.8,177"},
        {"many links, turned", "graph LR\na1[A longer text] --> A --> b1[A longer text]\n"
                               "a2 & a3 & a4 & a5 & a6 --> A", 100, 1,
         "257x218 rows of 280 turned at 39%\n0 51,15 102x30\n1 175,139 62x30\n2 175,201 102x30\n"
         "3 113,77 36x30\n4 145,15 36x30\n5 175,77 36x30\n6 206,15 36x30\n7 237,77 36x30\n0-1 "
         "57.9,30 80.9,80.5 83.5,85.4 86.6,89.9 90.1,93.9 94.1,97.4 98.6,100.4 103.6,103 "
         "150,124\n1-2 175,154 175,186\n3-1 125,92 160,124\n4-1 145.9,30 148.9,78.8 149.5,84.5 "
         "150.6,89.9 152.2,95.2 154.3,100.3 156.9,105.2 160,110 170,124\n5-1 175,92 180,124\n6-1 "
         "204.9,30 201.1,81.2 200.6,86.1 199.9,91 199,95.8 197.9,100.6 196.6,105.3 195,110 "
         "190,124\n7-1 225,92 200,124"},
        {"many links that come back", "graph TD\nA --> b & c & d & e\nb & c & d & e --> A", 0, 1,
         "213x94 any\n0 105,15 82x30\n1 17,77 34x30\n2 76,77 34x30\n3 135,77 34x30\n4 194,77 "
         "34x30\n0-1 70,30 18,62\n0-2 90,30 77,62\n0-3 110,30 124,62\n0-4 130,30 183,62\n1-0 28,62 "
         "80,30\n2-0 87,62 100,30\n3-0 134,62 120,30\n4-0 193,62 140,30"},
        {"many links that come back, across", "graph LR\nz --> A --> b & c --> A\nd & e --> A", 0, 1,
         "168x142 any\n0 17,15 34x30\n1 83,70 34x42\n2 149,42 34x30\n3 149,97 34x30\n4 17,70 "
         "34x30\n5 17,125 34x30\n0-1 34,24 66,55\n1-2 100,55 132,41\n1-3 100,75 132,88\n2-1 132,51 "
         "100,65\n3-1 132,98 100,85\n4-1 34,70 66,70\n5-1 34,116 66,85"},
        {"many links from a bar", "graph LR\nA@{ shape: fork } --> b & c & d & e & f & g --> h", 0, 1,
         "142x307 any\n0 4,152 8x62\n1 57,15 34x30\n2 57,70 34x30\n3 57,125 34x30\n4 57,180 "
         "34x30\n5 57,235 34x30\n6 57,290 34x30\n7 123,152 34x62\n0-1 8,127 40,24\n0-2 8,137 "
         "40,79\n0-3 8,147 40,134\n0-4 8,157 40,171\n0-5 8,167 40,226\n0-6 8,177 40,281\n1-7 74,24 "
         "106,127\n2-7 74,79 106,137\n3-7 74,134 106,147\n4-7 74,171 106,157\n5-7 74,226 "
         "106,167\n6-7 74,281 106,177"},
        {"many links in a group its own way",
         "graph TD\nsubgraph g\ndirection LR\na & b & c & d & e --> A\nend", 0, 1,
         "122x288 any\ngroup 0 0,0 120,286 title 57,4 6x10\n0 27,41 34x30\n1 27,96 34x30\n2 "
         "27,151 34x30\n3 27,206 34x30\n4 27,261 34x30\n5 93,151 34x52\n0-5 44,50 76,131\n1-5 "
         "44,105 76,141\n2-5 44,151 76,151\n3-5 44,197 76,161\n4-5 44,252 76,171"},
        {"many links in a group that one leaves",
         "graph TD\nsubgraph g\ndirection LR\na & b & c & d & e --> A\nend\nA --> B", 0, 1,
         "292x192 any\ngroup 0 0,0 290,128 title 142,4 6x10\n0 27,41 34x30\n1 86,41 34x30\n2 "
         "145,41 34x30\n3 204,41 34x30\n4 263,41 34x30\n5 145,103 52x30\n6 145,175 34x30\n0-5 "
         "38,56 125,88\n1-5 97,56 135,88\n2-5 145,56 145,88\n3-5 193,56 155,88\n4-5 252,56 "
         "165,88\n5-6 145,118 145,160"},
        {"many links into a dot", "graph TD\na & b & c & d & e --> A@{ shape: stop }", 0, 1,
         "272x80 any\n0 17,15 34x30\n1 76,15 34x30\n2 135,15 34x30\n3 194,15 34x30\n4 253,15 "
         "34x30\n5 135,70 16x16\n0-5 28,30 133,62.3\n1-5 87,30 134,62.1\n2-5 135,30 135,62\n3-5 "
         "183,30 136,62.1\n4-5 242,30 137,62.3"},
        {"into a flag's notch", "graph LR\nA --> B>b]", 0, 1,
         "112x32 any\n0 17,15 34x30\n1 88,15 44x30\n0-1 34,15 73,15"},
        {"out of a flag's notch", "graph RL\nA>a] --> B", 0, 1,
         "112x32 any\n0 88,15 44x30\n1 17,15 34x30\n0-1 73,15 34,15"},
        {"a stadium higher than wide", "graph LR\nA([a<br>b<br>c<br>d<br>e]) --> B & C & D & E", 0, 1,
         "130x197 any\n0 31,97 62x74\n1 111,15 34x30\n2 111,70 34x30\n3 111,125 34x30\n4 111,180 "
         "34x30\n0-1 48.9,66 94,24\n0-2 61,83.7 94,79\n0-3 61,110.8 94,116\n0-4 48.9,128 94,171"},
        {"a slanted box and its loops", "graph TD\nA & B & C & D --> E{Is it?}\nE -->|again| E\nE --> E", 0, 1,
         "216x112 any\n0 17,15 34x30\n1 76,15 34x30\n2 135,15 34x30\n3 194,15 34x30\n4 105,86 "
         "58x48\n0-4 28,30 82,81\n1-4 85.3,30 92.6,72.3\n2-4 125.4,30 103.5,63.3\n3-4 183,30 "
         "113.5,69\n4-4 126.8,80 148,80 149.8,80.2 151.3,80.7 152.5,81.5 153.3,82.7 153.8,84.2 "
         "154,86 154,86 153.8,87.8 153.3,89.3 152.5,90.5 151.3,91.3 149.8,91.8 148,92 126.8,92 "
         "at 174,86\n4-4 119.5,74 205.5,74 208.1,74.2 210.2,74.9 211.9,76.1 213.1,77.8 "
         "213.8,79.9 214,82.5 214,89.5 213.8,92.1 213.1,94.2 211.9,95.9 210.2,97.1 208.1,97.8 "
         "205.5,98 119.5,98"},
        {"in the order given",
         "graph TD\nstart[Start] & retry[Retry] & import[Import] & upload[Upload] --> check{Is it valid?}\n"
         "check --> results[/Results/] & errors[/Errors/] & queue[Queue]\nlate & later --> hub\n"
         "results & errors & queue --> hub --> db[(Database)]\nresults & errors & queue --> db", 0, 1,
         "423x314 any\n0 27,15 54x30\n1 106,15 54x30\n2 188,15 60x30\n3 273,15 60x30\n4 153,86 "
         "100x48\n5 51,165 80x30\n6 153,165 74x30\n7 394,165 54x30\n8 239,165 48x30\n9 315,165 "
         "54x30\n10 239,227 52x30\n11 239,293 72x38\n0-4 48,30 109,83.1\n1-4 121,30 132.9,71.7\n"
         "2-4 176.8,30 168,69.2\n3-4 249,30 197,83.1\n4-5 114.8,91.6 78.8,150\n4-6 153,110 "
         "153,150\n4-7 197,88.9 373,150\n8-10 239,180 239,212\n9-10 294,180 249,212\n5-10 "
         "85,162.9 97,173.4 101.1,176.8 105.4,179.7 109.9,182.3 114.6,184.6 119.4,186.4 "
         "124.5,187.9 219,212\n6-10 180.4,170.5 229,212\n7-10 373,180 259,212\n10-11 239,242 "
         "239,274\n5-11 68.4,180 118.1,222.8 127.2,230.3 136.6,237.4 146.3,244 156.2,250.3 "
         "166.5,256 177,261.4 209,276.7\n6-11 162.8,180 196.5,231.5 199.7,236.3 202.9,241.1 "
         "206.1,245.9 209.3,250.7 212.6,255.5 215.8,260.2 225.7,274.5\n7-11 383,180 265.1,275.9"},
        {"boxes with no links, in order",
         "graph TD\nA[Number 1]\nB[Number 2]\nC[Number 3]\nD[Number 4]\nE[Number 5]\nF[Number 6]", 300, 1,
         "268x94 rows of 360\n0 36,15 72x30\n1 133,15 72x30\n2 230,15 72x30\n3 36,77 72x30\n4 "
         "133,77 72x30\n5 230,77 72x30"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "flowchart layout: ", cases[i].name),
               flowlaid(&a, cases[i].src, cases[i].width, cases[i].all), cases[i].want);
    }

    // One that takes so long that no other is tried, but turned
    Arena a = t->perm;
    Buf   b(&a, 1<<14);
    print(&b, "graph LR\n");
    for (i32 i = 0; i < 300; i++) {
        for (i32 k = 1; k <= 3; k += 2) {
            print(&b, "b");
            print(&b, (i64)i);
            print(&b, " --> b");
            print(&b, (i64)(i + k));
            putbyte(&b, '\n');
        }
    }
    expect(t, "flowchart layout: a long one, turned", flowlaid(&a, finish(&b), 600, 0),
           "136x18632 rows of 500 turned");
}

// Which way a link's head points, one long: along the last of the link that
// is as long as the head, by where that begins.
static void test_flowtip(Test *t)
{
    static struct { Str name; ChartPt p[4]; i32 n; b32 start; Str want; } const cases[] = {
        {"straight",        {{0, 0}, {40, 0}},           2, 0, "40,0 1,0"},
        {"its start",       {{0, 0}, {40, 0}},           2, 1, "0,0 -1,0"},
        {"a corner",        {{0, 0}, {40, 0}, {40, 3}},  3, 0, "40,3 0.9,0.5"},
        {"a far corner",    {{0, 0}, {40, 0}, {40, 20}}, 3, 0, "40,20 0,1"},
        {"a corner, start", {{0, 0}, {0, 3}, {40, 3}},   3, 1, "0,0 -0.9,-0.5"},
        {"short",           {{0, 0}, {3, 0}, {3, 4}},    3, 0, "3,4 0.6,0.8"},
        {"nowhere",         {{5, 5}, {5, 5}},            2, 0, "5,5 0,0"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena     a = t->perm;
        ChartPt   p[4];
        for (i32 k = 0; k < countof(p); k++) {
            p[k] = cases[i].p[k];
        }
        GraphLink l = {};
        l.pts  = p;
        l.npts = cases[i].n;
        BoxTip r = boxtip(&l, cases[i].start, 8);
        Buf    b(&a, 64);
        printscenept(&b, r.p.x, r.p.y);
        putbyte(&b, ' ');
        printscenept(&b, r.v.x, r.v.y);
        expect(t, concat(&a, "flowchart tip: ", cases[i].name), finish(&b), cases[i].want);
    }
}

// What is drawn of a link from 0,0 by 50,0 to 50,40, with boxes over it.
static void test_flowcuts(Test *t)
{
    static struct { Str name; DgBox over[2]; Str want; } const cases[] = {
        {"clear",         {},
         "0,0 50,0 50,40"},
        {"in a line",     {{20, -5, 30, 5, 0}},
         "0,0 20,0 / 30,0 50,0 50,40"},
        {"in both",       {{20, -5, 30, 5, 0}, {45, 10, 55, 20, 0}},
         "0,0 20,0 / 30,0 50,0 50,10 / 50,20 50,40"},
        {"at the corner", {{40, -5, 60, 10, 0}},
         "0,0 40,0 / 50,10 50,40"},
        {"at its start",  {{-5, -5, 10, 5, 0}},
         "10,0 50,0 50,40"},
        {"at its end",    {{40, 30, 60, 50, 0}},
         "0,0 50,0 50,30"},
        {"over all",      {{-5, -5, 60, 50, 0}},
         ""},
        {"beside it",     {{20, 1, 30, 5, 0}, {51, 10, 60, 20, 0}},
         "0,0 50,0 50,40"},
        {"but its start", {{0.05f, -5, 20, 5, 0}},
         "20,0 50,0 50,40"},
        {"but its end",   {{40, 20, 60, 39.95f, 0}},
         "0,0 50,0 50,20"},
        {"but between",   {{10, -5, 20, 5, 0}, {20.05f, -5, 30, 5, 0}},
         "0,0 10,0 / 30,0 50,0 50,40"},
        {"but a corner",  {{20, -5, 49.97f, 5, 0}, {45, 0.2f, 55, 10, 0}},
         "0,0 20,0 / 50,0 50,0 50,0.2 / 50,10 50,40"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena     a      = t->perm;
        ChartPt   pts[]  = {{0, 0}, {50, 0}, {50, 40}};
        DgBox     over[] = {cases[i].over[0], cases[i].over[1]};
        BoxLink   b      = {};
        GraphLink l      = {};
        DgDraw    w      = {};
        l.pts     = pts;
        l.npts    = countof(pts);
        w.keep    = 1;
        w.b.perm  = &a;
        w.b.cap   = 8;
        w.b.items = alloc<ChartItem>(&a, w.b.cap);
        w.b.u     = 1;
        w.at      = 1;
        w.s       = 1;
        boxdrawlink(&w, &b, &l, over, countof(over));
        Buf out(&a, 256);
        for (iz k = 0; k < w.b.len; k++) {
            print(&out, k ? Str(" / ") : Str(""));
            for (i32 j = 0; j < w.b.items[k].npts; j++) {
                print(&out, j ? Str(" ") : Str(""));
                printscenept(&out, w.b.items[k].pts[j].x, w.b.items[k].pts[j].y);
            }
        }
        expect(t, concat(&a, "flowchart cuts: ", cases[i].name), finish(&out), cases[i].want);
    }
}

static void test_flowscene(Test *t)
{
    static struct { Str name, src; f32 width; Str want; } const cases[] = {
        {"small", "graph TD\nA[Start] -->|go| B{Is it?}\nB ==> C([End])", 400,
         "chart 60x186 plot 0,0 60,186 any\nname \"Flowchart, 3 boxes: Start, Is it?, End\"\n"
         "poly 3 30,75 26,67 34,67 dim\npath 2 30,31 30,47 w1.2 dim\npath 2 30,59 30,69 w1.2 dim\n"
         "poly 3 30,155 26,147 34,147 dim\npath 2 30,123 30,149 w2.6 dim\n"
         "rect 3,1 57,31 r2 dim@0.12\nrect 3,1 57,31 r2 w1 dim\n"
         "text 30,16 \"Start\" text center middle text\npoly 4 30,75 59,99 30,123 1,99 dim@0.12\n"
         "poly 4 30,75 59,99 30,123 1,99 w1 dim\ntext 30,99 \"Is it?\" text center middle text\n"
         "rect 5,155 55,185 r15 dim@0.12\nrect 5,155 55,185 r15 w1 dim\n"
         "text 30,170 \"End\" text center middle text\ntext 30,53 \"go\" small center middle text\n"},
        {"a group", "graph LR\nsubgraph g [Group]\nA\nend\nA -.-> B\n"
                    "style A fill:#f00,stroke-width:3px\nstyle g fill:#00f\n"
                    "style B stroke-dasharray:3", 400,
         "chart 134x68 plot 0,0 134,68 any\nname \"Flowchart, 2 boxes: A, B\"\n"
         "rect 1,1 67,67 r4 #0000c8@0.12\nrect 1,1 67,67 r4 w1 hue#0000c8\n"
         "poly 3 99,42 91,46 91,38 dim\npath 2 51,42 93,42 w1.2 dash4 dim\n"
         "rect 17,27 51,57 r2 #c80000@0.18\nrect 17,27 51,57 r2 w2.4 hue#c80000\n"
         "text 34,42 \"A\" text center middle text\nrect 99,27 133,57 r2 dim@0.12\n"
         "path 5 99,27 133,27 133,57 99,57 99,27 w1 dash4 dim\n"
         "text 116,42 \"B\" text center middle text\ntext 34,10 \"Group\" small center middle text\n"},
        {"shapes", "graph TD\nA[[a]]\nB[(b)]\nC(((c)))\nD>d]\nE@{ shape: text, label: e }\n"
                   "F@{ shape: fork }\nG@{ shape: stop }\nH@{ shape: start }\nI[/i/]\nJ(j)\nK((k))", 0,
         "chart 650x40 plot 0,0 650,40 any\n"
         "name \"Flowchart, 11 boxes: a, b, c, d, e, F, G, H, i, j, k\"\nrect 1,1 45,31 r2 dim@0.12\n"
         "rect 1,1 45,31 r2 w1 dim\nseg 8,1 8,31 w1 dim\nseg 38,1 38,31 w1 dim\n"
         "text 23,16 \"a\" text center middle text\n"
         "poly 26 70,7 70.6,5.4 72.3,4 75,2.8 78.5,1.8 82.6,1.2 87,1 91.4,1.2 95.5,1.8 99,2.8 "
         "101.7,4 103.4,5.4 104,7 104,33 103.4,34.6 101.7,36 99,37.2 95.5,38.2 91.4,38.8 87,39 "
         "82.6,38.8 78.5,38.2 75,37.2 72.3,36 70.6,34.6 70,33 dim@0.12\n"
         "poly 26 70,7 70.6,5.4 72.3,4 75,2.8 78.5,1.8 82.6,1.2 87,1 91.4,1.2 95.5,1.8 99,2.8 "
         "101.7,4 103.4,5.4 104,7 104,33 103.4,34.6 101.7,36 99,37.2 95.5,38.2 91.4,38.8 87,39 "
         "82.6,38.8 78.5,38.2 75,37.2 72.3,36 70.6,34.6 70,33 w1 dim\n"
         "path 13 104,7 103.4,8.6 101.7,10 99,11.2 95.5,12.2 91.4,12.8 87,13 82.6,12.8 78.5,12.2 "
         "75,11.2 72.3,10 70.6,8.6 70,7 w1 dim\ntext 87,26 \"b\" text center middle text\n"
         "circle 148,20 r19 dim@0.12\ncircle 148,20 r19 w1 dim\ncircle 148,20 r15 w1 dim\n"
         "text 148,20 \"c\" text center middle text\n"
         "poly 5 199,16 192,1 236,1 236,31 192,31 dim@0.12\n"
         "poly 5 199,16 192,1 236,1 236,31 192,31 w1 dim\n"
         "text 217.5,16 \"d\" text center middle text\ntext 278,16 \"e\" text center middle text\n"
         "rect 320,1 380,9 r2 dim\ncircle 413,9 r4 dim\ncircle 413,9 r8 w1 dim\ncircle 454,9 r8 dim\n"
         "poly 4 501,1 531,1 517,31 487,31 dim@0.12\npoly 4 501,1 531,1 517,31 487,31 w1 dim\n"
         "text 509,16 \"i\" text center middle text\nrect 556,1 590,31 r7 dim@0.12\n"
         "rect 556,1 590,31 r7 w1 dim\ntext 573,16 \"j\" text center middle text\n"
         "circle 632,18 r17 dim@0.12\ncircle 632,18 r17 w1 dim\n"
         "text 632,18 \"k\" text center middle text\n"},
        {"slanted shapes", "graph LR\nA{{a}} --> B[\\b\\] & C{{c}}\nB --> D[/d\\] & E[/e/]\nD --> F[\\f/]", 0,
         "chart 274x101 plot 0,0 274,101 any\nname \"Flowchart, 6 boxes: a, b, c, d, e, f\"\n"
         "poly 3 88.2,39 81.1,44.4 79.6,36.6 dim\npath 2 40.5,48 82.3,40.1 w1.2 dim\npoly 3 "
         "81.5,76 72.8,78 74.7,70.2 dim\npath 2 40.5,66 75.7,74.6 w1.2 dim\npoly 3 157.3,21.7 "
         "149.6,26.1 149.1,18.2 dim\npath 2 111.3,24.3 151.3,22 w1.2 dim\npoly 3 164.2,62 "
         "155.3,62 158.8,54.8 dim\npath 2 118.2,39 158.8,59.3 w1.2 dim\npoly 3 236,16 228,20 "
         "228,12 dim\npath 2 190,16 230,16 w1.2 dim\npoly 6 8.5,42 37.5,42 45,57 37.5,72 8.5,72 "
         "1,57 dim@0.12\npoly 6 8.5,42 37.5,42 45,57 37.5,72 8.5,72 1,57 w1 dim\ntext 23,57 "
         "\"a\" text center middle text\npoly 4 77,15 107,15 121,45 91,45 dim@0.12\npoly 4 77,15 "
         "107,15 121,45 91,45 w1 dim\ntext 99,30 \"b\" text center middle text\npoly 6 84.5,70 "
         "113.5,70 121,85 113.5,100 84.5,100 77,85 dim@0.12\npoly 6 84.5,70 113.5,70 121,85 "
         "113.5,100 84.5,100 77,85 w1 dim\ntext 99,85 \"c\" text center middle text\npoly 4 "
         "167,1 183,1 197,31 153,31 dim@0.12\npoly 4 167,1 183,1 197,31 153,31 w1 dim\ntext "
         "175,16 \"d\" text center middle text\npoly 4 167,56 197,56 183,86 153,86 dim@0.12\n"
         "poly 4 167,56 197,56 183,86 153,86 w1 dim\ntext 175,71 \"e\" text center middle text\n"
         "poly 4 229,1 273,1 259,31 243,31 dim@0.12\npoly 4 229,1 273,1 259,31 243,31 w1 dim\n"
         "text 251,16 \"f\" text center middle text\n"},
        {"groups' looks", "graph LR\nsubgraph g [Dashed]\nA\nend\nsubgraph h [Plain]\nB\nend\n"
                          "style g stroke-width:3px,stroke-dasharray:3", 0,
         "chart 74x159 plot 0,0 74,159 any\nname \"Flowchart, 2 boxes: A, B\"\nrect 1,1 73,67 r4 "
         "dim@0.05\npath 5 1,1 73,1 73,67 1,67 1,1 w2.4 dash4 dim@0.7\nrect 1,92 67,158 r4 "
         "dim@0.05\nrect 1,92 67,158 r4 w1 dim@0.7\nrect 20,27 54,57 r2 dim@0.12\nrect 20,27 "
         "54,57 r2 w1 dim\ntext 37,42 \"A\" text center middle text\nrect 17,118 51,148 r2 "
         "dim@0.12\nrect 17,118 51,148 r2 w1 dim\ntext 34,133 \"B\" text center middle text\n"
         "text 37,10 \"Dashed\" small center middle dim\ntext 34,101 \"Plain\" small center "
         "middle dim\n"},
        {"a group with no title", "graph TD\nA --> B\nsubgraph g [\" \"]\nB\nend", 0,
         "chart 56x116 plot 0,0 56,116 any\nname \"Flowchart, 2 boxes: A, B\"\nrect 1,63 55,115 "
         "r4 dim@0.05\nrect 1,63 55,115 r4 w1 dim@0.7\npoly 3 28,75 24,67 32,67 dim\npath 2 "
         "28,31 28,69 w1.2 dim\nrect 11,1 45,31 r2 dim@0.12\nrect 11,1 45,31 r2 w1 dim\ntext "
         "28,16 \"A\" text center middle text\nrect 11,75 45,105 r2 dim@0.12\nrect 11,75 45,105 "
         "r2 w1 dim\ntext 28,90 \"B\" text center middle text\n"},
        {"no title over a link", "graph TD\nB & C & D --> A\nsubgraph g [\" \"]\nA\nend", 0,
         "chart 154x116 plot 0,0 154,116 any\nname \"Flowchart, 4 boxes: B, C, D, A\"\nrect "
         "50,63 104,115 r4 dim@0.05\nrect 50,63 104,115 r4 w1 dim@0.7\npoly 3 66,75 57.8,71.5 "
         "63.9,66.3 dim\npath 2 29,31 62.1,70.4 w1.2 dim\npoly 3 77,75 73,67 81,67 dim\npath 2 "
         "77,31 77,69 w1.2 dim\npoly 3 88,75 90.1,66.3 96.2,71.5 dim\npath 2 125,31 91.9,70.4 "
         "w1.2 dim\nrect 1,1 35,31 r2 dim@0.12\nrect 1,1 35,31 r2 w1 dim\ntext 18,16 \"B\" text "
         "center middle text\nrect 60,1 94,31 r2 dim@0.12\nrect 60,1 94,31 r2 w1 dim\ntext 77,16 "
         "\"C\" text center middle text\nrect 119,1 153,31 r2 dim@0.12\nrect 119,1 153,31 r2 w1 "
         "dim\ntext 136,16 \"D\" text center middle text\nrect 60,75 94,105 r2 dim@0.12\nrect "
         "60,75 94,105 r2 w1 dim\ntext 77,90 \"A\" text center middle text\n"},
        {"heads", "graph LR\nA o--x B\nA <==> C\nA --- D", 0,
         "chart 102x142 plot 0,0 102,142 any\nname \"Flowchart, 4 boxes: A, B, C, D\"\n"
         "circle 37.6,59 r4 dim\nseg 63.5,35.2 62.7,23.9 w1.5 dim\nseg 57.4,29.9 68.7,29.1 w1.5 dim\n"
         "path 2 39.6,56.7 67,25 w1.2 dim\npoly 3 35,71 43,67 43,75 dim\n"
         "poly 3 67,71 59,75 59,67 dim\npath 2 41,71 61,71 w2.6 dim\npath 2 35,80 67,117 w1.2 dim\n"
         "rect 1,56 35,86 r2 dim@0.12\nrect 1,56 35,86 r2 w1 dim\n"
         "text 18,71 \"A\" text center middle text\nrect 67,1 101,31 r2 dim@0.12\n"
         "rect 67,1 101,31 r2 w1 dim\ntext 84,16 \"B\" text center middle text\n"
         "rect 67,56 101,86 r2 dim@0.12\nrect 67,56 101,86 r2 w1 dim\n"
         "text 84,71 \"C\" text center middle text\nrect 67,111 101,141 r2 dim@0.12\n"
         "rect 67,111 101,141 r2 w1 dim\ntext 84,126 \"D\" text center middle text\n"},
        {"a title", "graph TD\ntitle One\nA", 0,
         "chart 36x52 plot 0,0 36,52 any\nname \"One\"\nrect 1,21 35,51 r2 dim@0.12\n"
         "rect 1,21 35,51 r2 w1 dim\ntext 18,36 \"A\" text center middle text\n"
         "text 1,7 \"One\" bold left middle text\n"},
        {"smaller", "graph LR\nA[One box] --> B[Two boxes] --> C[Three boxes]", 60,
         "chart 60x101.7 plot 0,0 60,101.7\n"
         "name \"Flowchart, 3 boxes: One box, Two boxes, Three boxes\"\n"
         "poly 3 30,41.1 27.4,35.9 32.6,35.9 dim\npath 2 30,20.2 30,37.2 w0.8 dim\n"
         "poly 3 30,81.5 27.4,76.3 32.6,76.3 dim\npath 2 30,60.7 30,77.6 w0.8 dim\n"
         "rect 8.5,0.7 51.5,20.2 r1.3 dim@0.12\nrect 8.5,0.7 51.5,20.2 r1.3 w0.7 dim\n"
         "text 30,10.4 \"One box\" text x0.65 center middle text\n"
         "rect 4.6,41.1 55.4,60.7 r1.3 dim@0.12\nrect 4.6,41.1 55.4,60.7 r1.3 w0.7 dim\n"
         "text 30,50.9 \"Two boxes\" text x0.65 center middle text\n"
         "rect 0.7,81.5 59.3,101.1 r1.3 dim@0.12\nrect 0.7,81.5 59.3,101.1 r1.3 w0.7 dim\n"
         "text 30,91.3 \"Three boxes\" text x0.65 center middle text\n"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "flowchart scene: ", cases[i].name),
               dgscenestr(&a, cases[i].src, cases[i].width), cases[i].want);
    }
}
