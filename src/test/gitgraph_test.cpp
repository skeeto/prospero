// Tests of git graphs (diagram.cpp): each form of their source read as text
// (dgshowgit), each reason one isn't drawn for, their accessible names, what
// is said of what is pointed at, scenes as printscene prints them, and how
// large they are in which room. Then sources whose lines, names and labels
// are in each other's way, which must hold to the rules for all git graphs
// (diagramcheck.cpp), as random ones do in diagram_test.cpp.
//
// This is free and unencumbered software released into the public domain.

#define GIT "gitGraph\n"

static void test_gitgraphparse(Test *t)
{
    static struct { Str name, src, want; } const cases[] = {
        {"commits alone", GIT "commit\ncommit\ncommit",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\n1 \"main\" <0 \"\"\n2 \"main\" <1 \"\"\n"},
        {"all that a commit says",
         GIT "commit id: \"a\" msg: \"Add it\" tag: \"v1\" type: HIGHLIGHT\n"
         "commit type:REVERSE tag:\"x\"id:\"b\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"a\" - \"Add it\" tag \"v1\" highlight\n"
         "1 \"main\" <0 \"b\" tag \"x\" reverse\n"},
        {"messages", GIT "commit \"One\"\ncommit -m \"Two\"\ncommit message: \"Three\", id: \"3\"\n"
         "commit msg:\"Four\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\" - \"One\"\n1 \"main\" <0 \"\" - \"Two\"\n"
         "2 \"main\" <1 \"3\" - \"Three\"\n3 \"main\" <2 \"\" - \"Four\"\n"},
        {"several tags", GIT "commit tag: \"v1\" tag: \"latest\", tag: \"\"\ncommit tags: \"a, b\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\" tag \"v1\" tag \"latest\"\n"
         "1 \"main\" <0 \"\" tag \"a, b\"\n"},
        {"no quotes", GIT "commit id: abc123 tag: v1.0 type: highlight\n"
         "commit msg: Fix the bug, then test it tag: v2, id: x-y;commit id: a &amp; b",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"abc123\" tag \"v1.0\" highlight\n"
         "1 \"main\" <0 \"x-y\" - \"Fix the bug, then test it\" tag \"v2\"\n"
         "2 \"main\" <1 \"a & b\"\n"},
        {"commas beside texts without quotes",
         GIT "commit id: a,type: REVERSE,tag: v1,\nbranch dev,order: 2\n"
         "commit id: \"b\",msg: one, two,three\ncheckout main\nmerge dev,tag: \"v2\"\n"
         "cherry-pick id: b,msg: \"x\"\ncommit tag: 1,2",
         "LR apart\nbranch \"main\" color 0\n0 \"main\" \"a\" tag \"v1\" reverse\n"
         "branch \"dev\" <0 color 1 order 2 over\n1 \"dev\" <0 \"b\" - \"one, two,three\"\n"
         "2 \"main\" <0 <1 merge \"\" tag \"v2\"\n3 \"main\" <2 <1 pick \"b\" - \"x\"\n"
         "4 \"main\" <3 \"\" tag \"1,2\"\n"},
        {"equals signs", GIT "commit id=\"a\" tag = \"v1\"\nbranch b\ncommit id='c'",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"a\" tag \"v1\"\nbranch \"b\" <0 color 1\n"
         "1 \"b\" <0 \"c\"\n"},
        {"quotes in quotes", GIT "commit msg: \"say \\\"hi\\\" or 'no' \\\\ \\n\" id: 'it\\'s' \n"
         "commit msg: don't break\ncommit id: \"a 'b' c\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"it's\" - \"say \"hi\" or 'no' \\ \\n\"\n"
         "1 \"main\" <0 \"\" - \"don't break\"\n2 \"main\" <1 \"a 'b' c\"\n"},
        {"entities and marks", GIT "commit msg: \"A #35;1 &lt;b&gt; <br> `x`\"\ncommit \"a;b %% c\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\" - \"A #1 <b>|`x`\"\n"
         "1 \"main\" <0 \"\" - \"a;b %% c\"\n"},
        {"nothing said", GIT "commit id: \"\" msg: \"\" tag: \"\"\ncommit msg: \" \"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\n1 \"main\" <0 \"\"\n"},
        {"statements in a row", GIT "commit; commit id: \"a\";; branch b ; commit\n;\ncommit;",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\n1 \"main\" <0 \"a\"\n"
         "branch \"b\" <1 color 1\n2 \"b\" <1 \"\"\n3 \"b\" <2 \"\"\n"},
        {"comments", "%% before\ngitGraph %% hello\n  %% commit\n  commit %% id: \"a\"\n"
         "  commit id: \"b\"%% c\n\n  commit \"50%% off\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\n1 \"main\" <0 \"b\"\n"
         "2 \"main\" <1 \"\" - \"50%% off\"\n"},
        {"keywords in any case",
         "GITGRAPH\nCommit ID: \"a\"\nBRANCH b\nCommit TAG: \"v\" Type: Reverse\nCheckout main\n"
         "MERGE b",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"a\"\nbranch \"b\" <0 color 1 over\n"
         "1 \"b\" <0 \"\" tag \"v\" reverse\n2 \"main\" <0 <1 merge \"\"\n"},
        {"hashes", GIT "commit id: \"3f2a1b9 Fix the crash\"\ncommit id: \"3f2a1b9c0d4e: Second\"\n"
         "commit id: \"e83c5163316f89bfbde7d9ab23ca2e25604af290\"\ncommit id: \"deadbeef cafe\"\n"
         "commit id: \"1234567 days\"\ncommit id: \"abc12 short\" \n"
         "commit id: \"3f2a1b9 a\" msg: \"b\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"3f2a1b9\" - \"Fix the crash\"\n"
         "1 \"main\" <0 \"3f2a1b9…\" - \"Second\"\n2 \"main\" <1 \"e83c516…\"\n"
         "3 \"main\" <2 \"deadbeef cafe\"\n4 \"main\" <3 \"1234567 days\"\n"
         "5 \"main\" <4 \"abc12 short\"\n6 \"main\" <5 \"3f2a1b9 a\" - \"b\"\n"},
        {"hashes, and what is after them",
         GIT "commit id: \"3f2a1b9 - Fix it\"\ncommit id: \"3f2a1b9: Fix it\"\n"
         "commit id: \"3f2a1b9: - Fix it\"\ncommit id: \"3f2a1b9 -fix\"\n"
         "commit id: \"3f2a1b9 :bug: Fix it\"\ncommit id: \"3f2a1b9::x\"\ncommit id: \"3f2a1b9:\"\n"
         "commit id: \"3f2a1b9 : Fix it\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"3f2a1b9\" - \"Fix it\"\n"
         "1 \"main\" <0 \"3f2a1b9\" - \"Fix it\"\n2 \"main\" <1 \"3f2a1b9\" - \"Fix it\"\n"
         "3 \"main\" <2 \"3f2a1b9\" - \"-fix\"\n4 \"main\" <3 \"3f2a1b9\" - \":bug: Fix it\"\n"
         "5 \"main\" <4 \"3f2a1b9\" - \":x\"\n6 \"main\" <5 \"3f2a1b9\"\n"
         "7 \"main\" <6 \"3f2a1b9\" - \"Fix it\"\n"},
        {"a hash with a dash after it", GIT "commit id: \"abc1234-fix the door\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"abc1234-fix the door\"\n"},
        {"a colon, and a statement after it", "gitGraph: commit id: \"a\"; commit",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"a\"\n1 \"main\" <0 \"\"\n"},
        {"down", "gitGraph TB:\ncommit", "TB\nbranch \"main\" color 0\n0 \"main\" \"\"\n"},
        {"down as others have it", "gitGraph: TD\ncommit",
         "TB\nbranch \"main\" color 0\n0 \"main\" \"\"\n"},
        {"up", "gitGraph BT:\ncommit", "BT\nbranch \"main\" color 0\n0 \"main\" \"\"\n"},
        {"a direction, and a statement after it", "gitGraph LR: commit",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\n"},
        {"no blank before the direction's colon", "gitGraph TB: commit id: \"x\"",
         "TB\nbranch \"main\" color 0\n0 \"main\" \"x\"\n"},
        {"titles", "---\ntitle: Releases of 2026\n---\ngitGraph\ncommit",
         "title \"Releases of 2026\"\nLR\nbranch \"main\" color 0\n0 \"main\" \"\"\n"},
        {"a title, marks and all", "---\ntitle: a &amp;lt; b\n---\ngitGraph\ncommit",
         "title \"a &lt; b\"\nLR\nbranch \"main\" color 0\n0 \"main\" \"\"\n"},
        {"a title among statements", GIT "title The flow\naccTitle: x\naccDescr: y\ncommit",
         "title \"The flow\"\nLR\nbranch \"main\" color 0\n0 \"main\" \"\"\n"},
        {"the options of old", "gitGraph:\noptions\n{\n \"nodeSpacing\": 150\n}\nend\ncommit",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\n"},
        {"branches and merges", GIT "commit id: \"a\"\nbranch dev\ncommit id: \"b\"\ncheckout main\n"
         "merge dev tag: \"v1\"\ncommit",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"a\"\nbranch \"dev\" <0 color 1 over\n"
         "1 \"dev\" <0 \"b\"\n2 \"main\" <0 <1 merge \"\" tag \"v1\"\n3 \"main\" <2 \"\"\n"},
        {"all that a merge says", GIT "commit\nbranch b\ncommit\nswitch main\n"
         "merge b id: \"m\" msg: \"Merge it\" tag: \"v1\" type: REVERSE\nmerge b \"again\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"b\" <0 color 1 over\n"
         "1 \"b\" <0 \"\"\n2 \"main\" <0 <1 merge \"m\" - \"Merge it\" tag \"v1\" reverse\n"
         "3 \"main\" <2 <1 merge \"\" - \"again\"\n"},
        {"names in quotes",
         GIT "commit\nbranch \"my feature\"\ncommit\ncheckout main\nmerge \"my feature\"\n"
         "checkout 'my feature'\ncommit",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"my feature\" <0 color 1\n"
         "1 \"my feature\" <0 \"\"\n2 \"main\" <0 <1 merge \"\"\n3 \"my feature\" <1 \"\"\n"},
        {"names of every kind",
         GIT "commit\nbranch fix/issue#42\nbranch user@host\nbranch commit\nbranch größe\n"
         "branch a.b-c_d\nbranch 2.x\ncommit",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"fix/issue#42\" <0 color 1\n"
         "branch \"user@host\" <0 color 2\nbranch \"commit\" <0 color 3\n"
         "branch \"größe\" <0 color 4\nbranch \"a.b-c_d\" <0 color 5\nbranch \"2.x\" <0 color 6\n"
         "1 \"2.x\" <0 \"\"\n"},
        {"names in another case", GIT "commit\nbranch Feature\ncommit\ncheckout main\nmerge feature",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"Feature\" <0 color 1 over\n"
         "1 \"Feature\" <0 \"\"\n2 \"main\" <0 <1 merge \"\"\n"},
        {"names that differ in case",
         GIT "commit\nbranch Dev\ncommit\ncheckout main\nbranch dev\ncommit\ncheckout main\n"
         "merge Dev\nmerge dev",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"Dev\" <0 color 1 over\n"
         "1 \"Dev\" <0 \"\"\nbranch \"dev\" <0 color 2 over\n2 \"dev\" <0 \"\"\n"
         "3 \"main\" <0 <1 merge \"\"\n4 \"main\" <3 <2 merge \"\"\n"},
        {"names that two branches had",
         GIT "commit\nbranch Fix\ncommit\ncheckout main\nmerge fix\nbranch Fix\ncommit\n"
         "checkout main\nmerge fix",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"Fix\" <0 color 1 over\n"
         "1 \"Fix\" <0 \"\"\n2 \"main\" <0 <1 merge \"\"\nbranch \"Fix\" <2 color 2 over\n"
         "3 \"Fix\" <2 \"\"\n4 \"main\" <2 <3 merge \"\"\n"},
        {"orders", GIT "commit\nbranch b order: 3\ncommit\nbranch c order:-1.5\nbranch d",
         "LR apart\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"b\" <0 color 1 order 3\n"
         "1 \"b\" <0 \"\"\nbranch \"c\" <1 color 2 order -1.5\nbranch \"d\" <1 color 3\n"},
        {"an order for the first one",
         GIT "branch main order: 2\ncommit\nbranch dev order: 1\ncommit",
         "LR apart\nbranch \"main\" color 0 order 2\n0 \"main\" \"\"\n"
         "branch \"dev\" <0 color 1 order 1\n1 \"dev\" <0 \"\"\n"},
        {"an order for a branch that is there",
         GIT "commit\nbranch dev\nbranch dev order: 2\nbranch main order: 3\ncommit",
         "LR apart\nbranch \"main\" color 0 order 3\n0 \"main\" \"\"\n"
         "branch \"dev\" <0 color 1 order 2\n1 \"main\" <0 \"\"\n"},
        {"the first one's name and place",
         "%%{init: {'gitGraph': {'mainBranchName': 'trunk', 'mainBranchOrder': 2}}}%%\ngitGraph\n"
         "commit\nbranch b order: 1\ncommit\ncheckout trunk\nmerge b",
         "LR apart\nbranch \"trunk\" color 0 order 2\n0 \"trunk\" \"\"\n"
         "branch \"b\" <0 color 1 order 1 over\n1 \"b\" <0 \"\"\n2 \"trunk\" <0 <1 merge \"\"\n"},
        {"settings of what is drawn",
         "---\nconfig:\n  gitGraph:\n    parallelCommits: true\n    showBranches: false\n"
         "    showCommitLabel: false\n---\ngitGraph\ncommit",
         "LR apart parallel no names no labels\nbranch \"main\" color 0\n0 \"main\" \"\"\n"},
        {"master for main", GIT "commit\nbranch dev\ncommit\ncheckout master\nmerge dev",
         "LR\nbranch \"master\" color 0\n0 \"master\" \"\"\nbranch \"dev\" <0 color 1 over\n"
         "1 \"dev\" <0 \"\"\n2 \"master\" <0 <1 merge \"\"\n"},
        {"trunk for main, later",
         GIT "commit\nbranch dev\ncommit\ncheckout trunk\nmerge dev\nbranch main\ncommit",
         "LR\nbranch \"trunk\" color 0\n0 \"trunk\" \"\"\nbranch \"dev\" <0 color 1 over\n"
         "1 \"dev\" <0 \"\"\n2 \"trunk\" <0 <1 merge \"\"\nbranch \"main\" <2 color 2\n"
         "3 \"main\" <2 \"\"\n"},
        {"master beside main", GIT "commit\nbranch master\ncommit\ncheckout main\nmerge master",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"master\" <0 color 1 over\n"
         "1 \"master\" <0 \"\"\n2 \"main\" <0 <1 merge \"\"\n"},
        {"main made by hand", GIT "branch main\ncommit\nbranch dev\ncommit\ncheckout main\nmerge dev",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"dev\" <0 color 1 over\n"
         "1 \"dev\" <0 \"\"\n2 \"main\" <0 <1 merge \"\"\n"},
        {"main made after others", GIT "branch dev\ncommit\nbranch main\ncommit",
         "LR\nbranch \"dev\" color 0\n0 \"dev\" \"\"\nbranch \"main\" <0 color 1\n"
         "1 \"main\" <0 \"\"\n"},
        {"no first branch", GIT "branch a\ncommit\nbranch b\ncommit",
         "LR\nbranch \"a\" color 0\n0 \"a\" \"\"\nbranch \"b\" <0 color 1\n1 \"b\" <0 \"\"\n"},
        {"a first branch without commits", GIT "branch dev\ncommit\ncheckout main",
         "LR\nbranch \"main\" color 0\nbranch \"dev\" color 1\n0 \"dev\" \"\"\n"},
        {"checkout -b and switch -c",
         GIT "commit\ncheckout -b feature\ncommit\nswitch -c other\ncommit",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"feature\" <0 color 1\n"
         "1 \"feature\" <0 \"\"\nbranch \"other\" <1 color 2\n2 \"other\" <1 \"\"\n"},
        {"tabs for blanks",
         GIT "\tcommit\tid:\t\"a\"\ttag:\t\"v1\"\n\tcheckout\t-b\tother\n\tcommit\n"
         "\tcheckout\tmain\n\tmerge\t--no-ff\tother",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"a\" tag \"v1\"\n"
         "branch \"other\" <0 color 1 over\n1 \"other\" <0 \"\"\n2 \"main\" <0 <1 merge \"\"\n"},
        {"checkout of one not made", GIT "commit\ncheckout dev\ncommit\ncheckout main\nmerge dev",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"dev\" <0 color 1 over\n"
         "1 \"dev\" <0 \"\"\n2 \"main\" <0 <1 merge \"\"\n"},
        {"checkout of one not made, from another",
         GIT "commit\nbranch dev\ncommit\ncheckout feature\ncommit\ncheckout main\nmerge feature",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"dev\" <0 color 1\n"
         "1 \"dev\" <0 \"\"\nbranch \"feature\" <1 color 2 over\n2 \"feature\" <1 \"\"\n"
         "3 \"main\" <0 <2 merge \"\"\n"},
        {"checkout of what a commit says, too", GIT "commit msg: \"hotfix\"\ncheckout hotfix\ncommit",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\" - \"hotfix\"\nbranch \"hotfix\" <0 color 1\n"
         "1 \"hotfix\" <0 \"\"\n"},
        {"a branch from another",
         GIT "commit\nbranch dev\ncommit\ncheckout main\nbranch a from dev\ncommit\nbranch b main\n"
         "commit\nbranch c FROM \"dev\" order: 2",
         "LR apart\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"dev\" <0 color 1\n"
         "1 \"dev\" <0 \"\"\nbranch \"a\" <1 color 2\n2 \"a\" <1 \"\"\nbranch \"b\" <0 color 3\n"
         "3 \"b\" <0 \"\"\nbranch \"c\" <1 color 4 order 2\n"},
        {"a branch again, at the same place",
         GIT "commit\nbranch dev\nbranch dev\ncommit\nbranch dev",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"dev\" <0 color 1\n"
         "1 \"dev\" <0 \"\"\n"},
        {"a branch again, once merged",
         GIT "commit\nbranch fix\ncommit\ncheckout main\nmerge fix\nbranch fix\ncommit\n"
         "checkout main\nmerge fix\ncheckout fix\ncommit",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"fix\" <0 color 1 over\n"
         "1 \"fix\" <0 \"\"\n2 \"main\" <0 <1 merge \"\"\nbranch \"fix\" <2 color 2\n"
         "3 \"fix\" <2 \"\"\n4 \"main\" <2 <3 merge \"\"\n5 \"fix\" <3 \"\"\n"},
        {"colors after merges",
         GIT "commit\nbranch f0\ncommit\ncheckout main\nmerge f0\nbranch f1\ncommit\n"
         "checkout main\nmerge f1\nbranch f2\ncommit\ncheckout main\nmerge f2\nbranch a\n"
         "branch b\ncommit\nbranch c\ncommit",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"f0\" <0 color 1 over\n"
         "1 \"f0\" <0 \"\"\n2 \"main\" <0 <1 merge \"\"\nbranch \"f1\" <2 color 2 over\n"
         "3 \"f1\" <2 \"\"\n4 \"main\" <2 <3 merge \"\"\nbranch \"f2\" <4 color 3 over\n"
         "5 \"f2\" <4 \"\"\n6 \"main\" <4 <5 merge \"\"\nbranch \"a\" <6 color 4\n"
         "branch \"b\" <6 color 5\n7 \"b\" <6 \"\"\nbranch \"c\" <7 color 6\n8 \"c\" <7 \"\"\n"},
        {"no branch in the color of what it begins on",
         GIT "commit\nbranch b0\ncommit\ncheckout main\nbranch b1\ncommit\ncheckout main\n"
         "branch b2\ncommit\ncheckout main\nbranch b3\ncommit\ncheckout main\nbranch b4\n"
         "commit\ncheckout main\nbranch b5\ncommit\ncheckout main\nbranch b6\ncommit\n"
         "checkout main\nbranch b7\ncommit\ncheckout main\nbranch b8\ncommit\ncheckout main\n"
         "checkout b1\nbranch c\ncommit\ncheckout b0\nbranch d\ncommit\ncheckout b0\ncommit\n"
         "checkout b1\ncommit\ncheckout b2\ncommit\ncheckout b3\ncommit\ncheckout b4\ncommit\n"
         "checkout b5\ncommit\ncheckout b6\ncommit\ncheckout b7\ncommit\ncheckout b8\ncommit\n"
         "checkout main\ncommit",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"b0\" <0 color 1\n"
         "1 \"b0\" <0 \"\"\nbranch \"b1\" <0 color 2\n2 \"b1\" <0 \"\"\nbranch \"b2\" <0 color 3\n"
         "3 \"b2\" <0 \"\"\nbranch \"b3\" <0 color 4\n4 \"b3\" <0 \"\"\nbranch \"b4\" <0 color 5\n"
         "5 \"b4\" <0 \"\"\nbranch \"b5\" <0 color 6\n6 \"b5\" <0 \"\"\nbranch \"b6\" <0 color 7\n"
         "7 \"b6\" <0 \"\"\nbranch \"b7\" <0 color 8\n8 \"b7\" <0 \"\"\nbranch \"b8\" <0 color 9\n"
         "9 \"b8\" <0 \"\"\nbranch \"c\" <2 color 0\n10 \"c\" <2 \"\"\nbranch \"d\" <1 color 2\n"
         "11 \"d\" <1 \"\"\n12 \"b0\" <1 \"\"\n13 \"b1\" <2 \"\"\n14 \"b2\" <3 \"\"\n"
         "15 \"b3\" <4 \"\"\n16 \"b4\" <5 \"\"\n17 \"b5\" <6 \"\"\n18 \"b6\" <7 \"\"\n"
         "19 \"b7\" <8 \"\"\n20 \"b8\" <9 \"\"\n21 \"main\" <0 \"\"\n"},
        {"more branches than colors",
         GIT "commit\nbranch b0\ncommit\ncheckout main\nbranch b1\ncommit\ncheckout main\n"
         "branch b2\ncommit\ncheckout main\nbranch b3\ncommit\ncheckout main\nbranch b4\n"
         "commit\ncheckout main\nbranch b5\ncommit\ncheckout main\nbranch b6\ncommit\n"
         "checkout main\nbranch b7\ncommit\ncheckout main\nbranch b8\ncommit\ncheckout main\n"
         "branch b9\ncommit\ncheckout main\nbranch b10\ncommit\ncheckout main\ncommit\n"
         "checkout b0\ncommit\ncheckout b1\ncommit\ncheckout b2\ncommit\ncheckout b3\ncommit\n"
         "checkout b4\ncommit\ncheckout b5\ncommit\ncheckout b6\ncommit\ncheckout b7\ncommit\n"
         "checkout b8\ncommit\ncheckout b9\ncommit\ncheckout b10\ncommit\n",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"b0\" <0 color 1\n"
         "1 \"b0\" <0 \"\"\nbranch \"b1\" <0 color 2\n2 \"b1\" <0 \"\"\nbranch \"b2\" <0 color 3\n"
         "3 \"b2\" <0 \"\"\nbranch \"b3\" <0 color 4\n4 \"b3\" <0 \"\"\nbranch \"b4\" <0 color 5\n"
         "5 \"b4\" <0 \"\"\nbranch \"b5\" <0 color 6\n6 \"b5\" <0 \"\"\nbranch \"b6\" <0 color 7\n"
         "7 \"b6\" <0 \"\"\nbranch \"b7\" <0 color 8\n8 \"b7\" <0 \"\"\nbranch \"b8\" <0 color 9\n"
         "9 \"b8\" <0 \"\"\nbranch \"b9\" <0 color 1\n10 \"b9\" <0 \"\"\n"
         "branch \"b10\" <0 color 2\n11 \"b10\" <0 \"\"\n12 \"main\" <0 \"\"\n13 \"b0\" <1 \"\"\n"
         "14 \"b1\" <2 \"\"\n15 \"b2\" <3 \"\"\n16 \"b3\" <4 \"\"\n17 \"b4\" <5 \"\"\n"
         "18 \"b5\" <6 \"\"\n19 \"b6\" <7 \"\"\n20 \"b7\" <8 \"\"\n21 \"b8\" <9 \"\"\n"
         "22 \"b9\" <10 \"\"\n23 \"b10\" <11 \"\"\n"},
        {"a merge that git would refuse",
         GIT "commit\nbranch dev\ncheckout main\nmerge dev\nmerge dev\ncheckout dev\nmerge main",
         "LR\nbranch \"main\" color 0 over\n0 \"main\" \"\"\nbranch \"dev\" <0 color 1\n"
         "1 \"main\" <0 <0 merge \"\"\n2 \"main\" <1 <0 merge \"\"\n3 \"dev\" <0 <2 merge \"\"\n"},
        {"a merge with --no-ff",
         GIT "commit\nbranch f\ncommit\ncheckout main\nmerge --no-ff f tag: \"v1\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"f\" <0 color 1 over\n"
         "1 \"f\" <0 \"\"\n2 \"main\" <0 <1 merge \"\" tag \"v1\"\n"},
        {"a merge into one without commits",
         GIT "branch dev\ncommit id: \"a\"\ncheckout main\nmerge dev\ncommit",
         "LR\nbranch \"main\" color 0\nbranch \"dev\" color 1 over\n0 \"dev\" \"a\"\n"
         "1 \"main\" <0 merge \"\"\n2 \"main\" <1 \"\"\n"},
        {"merges from one that goes on",
         GIT "commit\nbranch dev\ncommit\ncheckout main\nmerge dev\ncheckout dev\ncommit\n"
         "checkout main\nmerge dev",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\"\nbranch \"dev\" <0 color 1 over\n"
         "1 \"dev\" <0 \"\"\n2 \"main\" <0 <1 merge \"\"\n3 \"dev\" <1 \"\"\n"
         "4 \"main\" <2 <3 merge \"\"\n"},
        {"a cherry-pick",
         GIT "commit id: \"a\"\nbranch rel\ncommit\ncheckout main\ncommit id: \"b\" msg: \"Fix\"\n"
         "checkout rel\ncherry-pick id: \"b\" tag: \"v1.1\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"a\"\nbranch \"rel\" <0 color 1\n"
         "1 \"rel\" <0 \"\"\n2 \"main\" <0 \"b\" - \"Fix\"\n"
         "3 \"rel\" <1 <2 pick \"b\" tag \"v1.1\"\n"},
        {"cherry-picks by hash, message and tag",
         GIT "commit id: \"3f2a1b9 Fix\"\ncommit \"Two words\"\ncommit tag: \"v3\"\nbranch rel\n"
         "cherry-pick id: \"3f2a1b9\"\ncherry-pick 3f2a\ncherry-pick \"Two words\"\n"
         "cherry-pick id: v3 msg: \"Taken\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"3f2a1b9\" - \"Fix\"\n"
         "1 \"main\" <0 \"\" - \"Two words\"\n2 \"main\" <1 \"\" tag \"v3\"\n"
         "branch \"rel\" <2 color 1\n3 \"rel\" <2 <0 pick \"3f2a1b9\"\n"
         "4 \"rel\" <3 <0 pick \"3f2a1b9\"\n5 \"rel\" <4 <1 pick \"Two words\"\n"
         "6 \"rel\" <5 <2 pick \"v3\" - \"Taken\"\n"},
        {"cherry-picks of what two are called",
         GIT "commit id: \"x\"\nbranch a\ncommit id: \"x\"\ncherry-pick id: \"x\"\ncheckout main\n"
         "cherry-pick id: \"x\"\ncommit id: \"x\"\ncherry-pick id: \"x\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"x\"\nbranch \"a\" <0 color 1\n"
         "1 \"a\" <0 \"x\"\n2 \"a\" <1 <0 pick \"x\"\n3 \"main\" <0 <1 pick \"x\"\n"
         "4 \"main\" <3 \"x\"\n5 \"main\" <4 <1 pick \"x\"\n"},
        {"a cherry-pick of the last of two",
         GIT "commit id: \"a\"\nbranch b\ncommit id: \"x\"\ncheckout main\ncommit\nbranch c\n"
         "commit id: \"x\"\ncheckout main\ncherry-pick id: \"x\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"a\"\nbranch \"b\" <0 color 1\n"
         "1 \"b\" <0 \"x\"\n2 \"main\" <0 \"\"\nbranch \"c\" <2 color 2\n3 \"c\" <2 \"x\"\n"
         "4 \"main\" <2 <3 pick \"x\"\n"},
        {"an id before a message, a tag and a hash",
         GIT "commit id: \"v1\"\ncommit msg: \"v1\"\ncommit tag: \"v1\"\nbranch r\n"
         "cherry-pick id: \"v1\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"v1\"\n1 \"main\" <0 \"\" - \"v1\"\n"
         "2 \"main\" <1 \"\" tag \"v1\"\nbranch \"r\" <2 color 1\n3 \"r\" <2 <0 pick \"v1\"\n"},
        {"cherry-picks of what is said after a hash",
         GIT "commit id: \"0badc0de: Fix leak\"\nbranch r\ncherry-pick id: \"Fix leak\"\n"
         "cherry-pick id: \"0badc0de: Fix leak\"\ncherry-pick 0badc0d",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"0badc0de\" - \"Fix leak\"\n"
         "branch \"r\" <0 color 1\n1 \"r\" <0 <0 pick \"0badc0de\"\n"
         "2 \"r\" <1 <0 pick \"0badc0de\"\n3 \"r\" <2 <0 pick \"0badc0de\"\n"},
        {"cherry-picks by a part of a hash",
         GIT "commit id: \"48210ab\"\ncommit id: \"abcd123 x\"\ncommit id: \"1234567 Fix\"\n"
         "branch r\ncherry-pick id: \"4821\"\ncherry-pick abcd\ncherry-pick id: \"1234567\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"48210ab\"\n1 \"main\" <0 \"abcd123\" - \"x\"\n"
         "2 \"main\" <1 \"1234567 Fix\"\nbranch \"r\" <2 color 1\n3 \"r\" <2 <0 pick \"48210ab\"\n"
         "4 \"r\" <3 <1 pick \"abcd123\"\n5 \"r\" <4 <2 pick \"1234567 Fix\"\n"},
        {"a cherry-pick by a message, not a tag",
         GIT "commit msg: \"x\"\ncommit tag: \"x\"\nbranch r\ncherry-pick id: \"x\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\" - \"x\"\n1 \"main\" <0 \"\" tag \"x\"\n"
         "branch \"r\" <1 color 1\n2 \"r\" <1 <0 pick \"x\"\n"},
        {"a cherry-pick of a cherry-pick",
         GIT "commit id: \"x\"\nbranch a\ncherry-pick id: \"x\" msg: \"Taken\"\nbranch b\n"
         "cherry-pick id: \"Taken\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"x\"\nbranch \"a\" <0 color 1\n"
         "1 \"a\" <0 <0 pick \"x\" - \"Taken\"\nbranch \"b\" <1 color 2\n2 \"b\" <1 <1 pick \"x\"\n"},
        {"cherry-picks of merges",
         GIT "commit id: \"a\"\nbranch b\ncommit id: \"b\"\ncheckout main\nmerge b id: \"m\"\n"
         "branch rel\ncherry-pick id: \"m\" parent: \"a\"\ncherry-pick id: \"m\" parent: b\n"
         "cherry-pick id: \"m\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"a\"\nbranch \"b\" <0 color 1 over\n"
         "1 \"b\" <0 \"b\"\n2 \"main\" <0 <1 merge \"m\"\nbranch \"rel\" <2 color 2\n"
         "3 \"rel\" <2 <2 pick \"m\"\n4 \"rel\" <3 <2 pick \"m\"\n5 \"rel\" <4 <2 pick \"m\"\n"},
        {"a parent that is a cherry-pick",
         GIT "commit id: \"a\"\nbranch b\ncherry-pick id: \"a\"\ncheckout main\ncommit id: \"c\"\n"
         "merge b id: \"m\"\nbranch rel\ncherry-pick id: \"m\" parent: \"a\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"a\"\nbranch \"b\" <0 color 1 over\n"
         "1 \"b\" <0 <0 pick \"a\"\n2 \"main\" <0 \"c\"\n3 \"main\" <2 <1 merge \"m\"\n"
         "branch \"rel\" <3 color 2\n4 \"rel\" <3 <3 pick \"m\"\n"},
        {"parents by message, tag and hash",
         GIT "commit \"One\"\nbranch b\ncommit tag: \"v1\"\ncheckout main\nmerge b id: \"m\"\n"
         "branch rel\ncherry-pick id: \"m\" parent: \"One\"\ncherry-pick id: \"m\" parent: \"v1\"\n"
         "checkout main\ncommit id: \"3f2a1b9 Two\"\nmerge b id: \"n\"\n"
         "cherry-pick id: \"n\" parent: \"3f2a1b9\"",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"\" - \"One\"\nbranch \"b\" <0 color 1 over\n"
         "1 \"b\" <0 \"\" tag \"v1\"\n2 \"main\" <0 <1 merge \"m\"\nbranch \"rel\" <2 color 2\n"
         "3 \"rel\" <2 <2 pick \"m\"\n4 \"rel\" <3 <2 pick \"m\"\n"
         "5 \"main\" <2 \"3f2a1b9\" - \"Two\"\n6 \"main\" <5 <1 merge \"n\"\n"
         "7 \"main\" <6 <6 pick \"n\"\n"},
        {"a cherry-pick from no other",
         GIT "commit id: \"a\"\ncommit\ncherry-pick id: \"a\" parent: \"\" ",
         "LR\nbranch \"main\" color 0\n0 \"main\" \"a\"\n1 \"main\" <0 \"\"\n"
         "2 \"main\" <1 <0 pick \"a\"\n"},
        {"a cherry-pick into one without commits",
         GIT "branch dev\ncommit id: \"a\"\ncheckout main\ncherry-pick id: \"a\"",
         "LR\nbranch \"main\" color 0\nbranch \"dev\" color 1\n0 \"dev\" \"a\"\n"
         "1 \"main\" <0 pick \"a\"\n"},
        {"a cherry-pick of a long id",
         GIT "commit id: \"words and words and words and words and words and words and words and "
         "words and words and words and words and words and words and words and words and words "
         "and words and words and words and words and words and words and words and words and "
         "words and words and words and words and words and words and more\"\nbranch b\n"
         "cherry-pick id: \"words and words and words and words and words and words and words and "
         "words and words and words and words and words and words and words and words and words "
         "and words and words and words and words and words and words and words and words and "
         "words and words and words and words and words and words and more\" msg: \"Taken\"",
         "LR\nbranch \"main\" color 0\n"
         "0 \"main\" \"words and words and words and words and words and words and words and "
         "words and words and words and words and words and words and words and words and words "
         "and words and words and words and words and words and words and words and words and "
         "words and words and words and words and words and words and more\"\n"
         "branch \"b\" <0 color 1\n"
         "1 \"b\" <0 <0 pick \"words and words and words and words and words and words and words "
         "and words and words and words and words and words and words and words and words and "
         "words and words and words and words and words and …\" - \"Taken\"\n"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "git graphs: ", cases[i].name), dgparsed(&a, cases[i].src), cases[i].want);
    }

    static struct { Str name, src, why; } const whys[] = {
        {"another word", GIT "commit\nrebase main", "line 3: can't read rebase main"},
        {"no quotes around a message", GIT "commit Fix the crash", "line 2: can't read Fix the crash"},
        {"a key there is not", GIT "commit id: \"a\" author: \"Bob\"",
         "line 2: can't read author: \"Bob\""},
        {"a key twice", GIT "commit id: \"a\" msg: \"x\" id: \"b\"", "line 2: can't read id: \"b\""},
        {"a message twice", GIT "commit msg:\"Four\" \"Five\"", "line 2: can't read \"Five\""},
        {"an order for a commit", GIT "commit order: 1", "line 2: can't read order: 1"},
        {"a tag for a branch", GIT "branch b tag: \"x\"", "line 2: can't read tag: \"x\""},
        {"a message for a checkout", GIT "checkout main \"x\"", "line 2: can't read \"x\""},
        {"a type for a cherry-pick", GIT "commit id: \"a\"\ncherry-pick id: \"a\" type: REVERSE",
         "line 3: can't read type: REVERSE"},
        {"no end to a quote", GIT "commit\ncommit id: \"a", "line 3: can't read id: \"a"},
        {"a quote over lines", GIT "commit msg: \"one\ntwo\"", "line 2: can't read msg: \"one"},
        {"a quote inside", GIT "commit msg: 5\" wide", "line 2: can't read msg: 5\" wide"},
        {"no value", GIT "commit id:", "line 2: can't read id:"},
        {"no value before the next", GIT "commit id: tag: \"x\"", "line 2: can't read id: tag: \"x\""},
        {"no colon", GIT "commit id a", "line 2: can't read id a"},
        {"another type", GIT "commit type: MERGE", "line 2: can't read type: MERGE"},
        {"another option", GIT "commit --amend", "line 2: can't read --amend"},
        {"another option of a merge", GIT "commit\nbranch f\ncommit\ncheckout main\nmerge --squash f",
         "line 6: can't read merge --squash f"},
        {"another option of a branch", GIT "commit\nbranch -d f", "line 3: can't read branch -d f"},
        {"no name", GIT "commit\nbranch", "line 3: can't read branch"},
        {"two branches but for case",
         GIT "commit\nbranch Fix\ncommit\ncheckout main\nbranch FIX\ncommit\ncheckout main\n"
         "merge fix",
         "line 9: no branch is called fix"},
        {"a colon for a blank", GIT "commit\ncheckout -b:dev", "line 3: can't read checkout -b:dev"},
        {"an empty name", GIT "commit\nbranch \"\"", "line 3: can't read branch \"\""},
        {"a name of two words", GIT "commit\nbranch my feature",
         "line 3: can't read branch my feature"},
        {"a name, and more", GIT "commit\ncheckout main now", "line 3: can't read now"},
        {"two statements without an end", GIT "commit id: \"a\" branch b",
         "line 2: can't read branch b"},
        {"a word that begins as one does", GIT "commits\ncommit", "line 2: can't read commits"},
        {"an order that is no number", GIT "commit\nbranch b order: first",
         "line 3: can't read order: first"},
        {"an order that is no number for one that is there", GIT "commit\nbranch main order: first",
         "line 3: can't read order: first"},
        {"a branch from none", GIT "commit\nbranch b from dev", "line 3: no branch is called dev"},
        {"a branch from nothing", GIT "commit\nbranch b from", "line 3: can't read branch b from"},
        {"a branch that is there", GIT "commit\nbranch b\ncommit\ncheckout main\ncommit\nbranch b",
         "line 7: there is a branch b already"},
        {"a branch that is there, merged once",
         GIT "commit\nbranch b\ncommit\ncheckout main\nmerge b\ncheckout b\ncommit\ncheckout main\n"
         "branch b",
         "line 10: there is a branch b already"},
        {"main again", GIT "commit\nbranch b\ncommit\ncheckout main\ncheckout b\nbranch main",
         "line 7: there is a branch main already"},
        {"a checkout of a commit", GIT "commit id: \"a\"\ncommit\ncheckout a",
         "line 4: a is a commit, not a branch"},
        {"a checkout of a tag", GIT "commit tag: \"v1.0\"\ncommit\ncheckout v1.0",
         "line 4: v1.0 is a commit, not a branch"},
        {"a checkout of a commit by its hash",
         GIT "commit id: \"3f2a1b9 Fix\"\ncommit\ncheckout 3f2a1b9",
         "line 4: 3f2a1b9 is a commit, not a branch"},
        {"a checkout of a commit by a part of its hash",
         GIT "commit id: \"3f2a1b9c0d1e2f3a4b5c6d7e8f90a1b2c3d4e5f6\"\ncheckout 3f2a1b9",
         "line 3: 3f2a1b9 is a commit, not a branch"},
        {"a checkout of HEAD", GIT "commit\ncheckout HEAD", "line 3: no branch is called HEAD"},
        {"a checkout of one before", GIT "commit\ncommit\ncheckout main~1",
         "line 4: no branch is called main~1"},
        {"a checkout of a parent", GIT "commit\ncommit\ncheckout main^",
         "line 4: no branch is called main^"},
        {"main when it is another", GIT "commit\nbranch dev\ncommit\ncheckout master\ncheckout main",
         "line 6: no branch is called main"},
        {"master, when main was made by hand", GIT "branch main\ncommit\ncheckout master",
         "line 4: no branch is called master"},
        {"a first branch that may be another",
         GIT "commit\nbranch dev\ncommit\ncheckout feature\ncommit",
         "line 5: no branch is called feature"},
        {"a merge of none", GIT "commit\nmerge dev", "line 3: no branch is called dev"},
        {"a merge into itself", GIT "commit\nbranch dev\ncommit\nmerge dev",
         "line 5: can't merge dev into itself"},
        {"a merge of one without commits", GIT "branch dev\ncheckout main\ncommit\nmerge dev",
         "line 5: dev has no commits yet"},
        {"a cherry-pick of none", GIT "commit id: \"a\"\ncherry-pick id: \"b\"",
         "line 3: no commit is called b"},
        {"a cherry-pick of none, beside others",
         GIT "commit id: \"a\"\nbranch b\ncommit id: \"b\"\ncherry-pick id: \"zzz\"",
         "line 5: no commit is called zzz"},
        {"a cherry-pick of nothing", GIT "commit id: \"a\"\ncherry-pick",
         "line 3: can't read cherry-pick"},
        {"a cherry-pick, its id empty", GIT "commit id: \"a\"\ncherry-pick id: \"\"",
         "line 3: can't read cherry-pick id: \"\""},
        {"a cherry-pick of an option", GIT "commit id: \"a\"\ncherry-pick -x a",
         "line 3: can't read -x a"},
        {"a cherry-pick by few letters", GIT "commit id: \"3f2a1b9 Fix\"\ncherry-pick id: \"3f2\"",
         "line 3: no commit is called 3f2"},
        {"a cherry-pick by a part of a number",
         GIT "commit id: \"20261228123456\"\nbranch b\ncommit\ncherry-pick id: \"2026122\"",
         "line 5: no commit is called 2026122"},
        {"a cherry-pick by few figures", GIT "commit id: \"1234567 Fix\"\ncherry-pick id: \"123456\"",
         "line 3: no commit is called 123456"},
        {"a cherry-pick by a number that is no hash",
         GIT "commit id: \"2024 plan\"\ncherry-pick id: \"2024\"",
         "line 3: no commit is called 2024"},
        {"another parent",
         GIT "commit id: \"a\"\nbranch b\ncommit id: \"b\"\ncheckout main\nmerge b id: \"m\"\n"
         "branch r\ncommit id: \"r\"\ncherry-pick id: \"m\" parent: \"r\"",
         "line 9: r isn't a parent of what is picked"},
        {"from right to left", "gitGraph RL:\ncommit",
         "line 1: can't draw a git graph from right to left"},
        {"no end to the options of old", "gitGraph:\noptions\n{\n}\ncommit",
         "line 2: no end for its options"},
        {"nothing", "gitGraph", "nothing to draw"},
        {"nothing but branches", GIT "branch a\nbranch b\ncheckout a", "nothing to draw"},
    };
    for (iz i = 0; i < countof(whys); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "no git graph: ", whys[i].name),
               dgparsed(&a, whys[i].src), concat(&a, "why: ", whys[i].why));
    }

    static struct { Str name, src, want; } const names[] = {
        {"its branches",
         GIT "commit\ncommit\nbranch dev\ncommit\ncheckout main\nmerge dev\nbranch fix\n"
         "checkout dev\nmerge main\ncheckout main\nmerge fix\ncheckout dev\nmerge fix",
         "Git graph, 3 branches: main, 4 commits, merged into dev; dev from main, 3 commits, "
         "merged into main; fix from main, 0 commits, merged into main, dev"},
        {"one branch", GIT "commit", "Git graph, 1 branch: main, 1 commit"},
        {"its title", "---\ntitle: The flow\n---\ngitGraph\ncommit", "The flow"},
        {"its own",
         "---\ntitle: The flow\n---\ngitGraph\naccTitle: How we release\naccDescr {\n  From dev\n"
         "  to main.\n}\ncommit",
         "How we release. From dev to main."},
        {"its title, marks and all", "---\ntitle: a &amp;lt; b\n---\ngitGraph\ncommit", "a &lt; b"},
        {"its description in one line", GIT "accDescr { From dev to main. }\ncommit",
         "Git graph, 1 branch: main, 1 commit. From dev to main."},
        {"as many as there is room for",
         GIT "commit\nbranch feature/number-0\ncommit\nbranch feature/number-1\ncommit\n"
         "branch feature/number-2\ncommit\nbranch feature/number-3\ncommit\n"
         "branch feature/number-4\ncommit\nbranch feature/number-5\ncommit\n"
         "branch feature/number-6\ncommit\nbranch feature/number-7\ncommit\n"
         "branch feature/number-8\ncommit\n",
         "Git graph, 10 branches: main, 1 commit; feature/number-0 from main, 1 commit; "
         "feature/number-1 from feature/number-0, 1 commit; feature/number-2 from "
         "feature/number-1, 1 commit; and 6 more"},
        {"names that are long", GIT "commit\n"
         "branch "
         "long-long-long-long-long-long-long-long-long-long-long-long-long-long-long-long-long-"
         "long-long-long-long-long-long-long-long-long-long-long-long-long-name\ncommit\nbranch b\n"
         "commit",
         "Git graph, 3 branches: main, 1 commit; and 2 more"},
    };
    for (iz i = 0; i < countof(names); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "a git graph's name: ", names[i].name), dgnamed(&a, names[i].src), names[i].want);
    }
}

// What is said of a git graph's commits, then of its branches, a line each.
static Str ggtips(Arena *a, Str src)
{
    Arena    s   = carve(a, 1<<20);
    Str      why = {};
    Diagram *d   = diagramparse(a, s, src, &why);
    Buf      b(a, 1<<10);
    if (!d || !d->git) {
        return why;
    }
    GitGraph *g = d->git;
    for (i32 i = 0; i < g->ncommits+g->nbranches; i++) {
        Str tip = i<g->ncommits ? g->commits[i].tip : g->branches[i - g->ncommits].tip;
        for (Cut c = {{}, tip, 1}; c.ok;) {
            c = cut(c.tail, '\n');
            print(&b, c.head);
            print(&b, c.ok ? Str(" | ") : Str("\n"));
        }
    }
    return finish(&b);
}

// How large a git graph is in a room, which may have a height; whether it is
// a log there, and the same in more; and its text's scale if that is smaller.
static Str ggsize(Arena *a, Str src, f32 width, f32 height)
{
    Arena        s   = carve(a, 1<<22);
    Str          why = {};
    ChartMeasure m   = chartfixed();
    Diagram     *d   = diagramparse(a, s, src, &why);
    ChartScene   r   = diagramscene(a, s, d, width, 1, &m, height);
    Buf          b(a, 64);
    printfloat(&b, r.w, 1);
    putbyte(&b, 'x');
    printfloat(&b, r.h, 1);
    print(&b, dgclaid(*a, d, &m, height>0 ? 0 : width, 1).git.log ? Str(" log") : Str(""));
    print(&b, r.any ? Str(" any") : Str(""));
    f32 scale = 0;
    for (iz i = 0; i < r.len; i++) {
        scale = r.items[i].scale>0 ? r.items[i].scale : scale;
    }
    if (scale>0 && scale<1) {
        print(&b, " x");
        printfloat(&b, scale, 2);
    }
    return finish(&b);
}

static void test_gitgraphscene(Test *t)
{
    static struct { Str name, src, want; } const tips[] = {
        {"commits",
         GIT "commit id: \"a\" msg: \"Add it\" tag: \"v1\" tag: \"latest\" type: HIGHLIGHT\n"
         "commit \"Two\\nlines<br>of it\" type: REVERSE\ncommit\ncommit tag: \"v2\"\n"
         "commit id: \"3f2a1b9c0d4e5f Fix the crash\"",
         "Commit: a | Message: Add it | Branch: main | Tags: v1, latest | Type: highlight\n"
         "Message: Two lines of it | Branch: main | Type: reverse\nCommit: no id | Branch: main\n"
         "Commit: no id | Branch: main | Tag: v2\n"
         "Commit: 3f2a1b9c0d4e5f Fix the crash | Branch: main\nBranch: main | Commits: 5\n"},
        {"merges", GIT "commit id: \"a\"\nbranch dev\ncommit\ncheckout main\nmerge dev\n"
         "merge dev id: \"m\" msg: \"Merge it\" tag: \"v1\" type: REVERSE\nmerge dev \"Again\"",
         "Commit: a | Branch: main\nCommit: no id | Branch: dev\nMerge: dev into main\n"
         "Merge: dev into main | Commit: m | Message: Merge it | Tag: v1 | Type: reverse\n"
         "Merge: dev into main | Message: Again\nBranch: main | Commits: 4\n"
         "Branch: dev | From: a on main | Commits: 1 | Merged into: main\n"},
        {"cherry-picks",
         GIT "commit id: \"a\"\nbranch dev\ncommit id: \"b\" msg: \"Fix it\"\ncommit \"No id\"\n"
         "checkout main\nmerge dev id: \"m\"\nbranch rel\ncherry-pick id: \"b\" tag: \"v1\"\n"
         "cherry-pick \"No id\" msg: \"Taken\"\ncherry-pick id: \"m\" parent: \"a\"\n"
         "cherry-pick id: \"Taken\"",
         "Commit: a | Branch: main\nCommit: b | Message: Fix it | Branch: dev\n"
         "Message: No id | Branch: dev\nMerge: dev into main | Commit: m\n"
         "Cherry-pick: b | From: dev | Message: Fix it | Branch: rel | Tag: v1\n"
         "Cherry-pick: No id | From: dev | Message: Taken | Branch: rel\n"
         "Cherry-pick: m | From: main | Branch: rel | Parent: a\n"
         "Cherry-pick: No id | From: rel | Message: Taken | Branch: rel\n"
         "Branch: main | Commits: 2\n"
         "Branch: dev | From: a on main | Commits: 2 | Merged into: main\n"
         "Branch: rel | From: m on main | Commits: 4\n"},
        {"branches",
         GIT "commit\nbranch a\nbranch b\ncommit \"Words\"\ncommit\ncheckout main\nmerge b\n"
         "branch c\ncommit id: \"x\"\nbranch d\ncheckout b\nmerge c\ncheckout main\nmerge b\n"
         "merge c",
         "Commit: no id | Branch: main\nMessage: Words | Branch: b\nCommit: no id | Branch: b\n"
         "Merge: b into main\nCommit: x | Branch: c\nMerge: c into b\nMerge: b into main\n"
         "Merge: c into main\nBranch: main | Commits: 4\nBranch: a | From: main | Commits: 0\n"
         "Branch: b | From: main | Commits: 3 | Merged into: main\n"
         "Branch: c | From: main | Commits: 1 | Merged into: b, main\n"
         "Branch: d | From: x on c | Commits: 0\n"},
        {"texts that are long",
         GIT "commit msg: \"words and words and words and words and words and words and words and "
         "words and words and words and words and words and words and words and words and words "
         "and words and words and words and words and words and words and words and words and "
         "words and words and words and words and words and words and more\"\n"
         "branch "
         "long-long-long-long-long-long-long-long-long-long-long-long-long-long-long-long-long-"
         "long-long-long-long-long-long-long-long-long-long-long-long-long-name",
         "Message: words and words and words and words and words and words and words and words "
         "and words and words and words and words and words and words and words and words and "
         "words and words and words and words and … | Branch: main\nBranch: main | Commits: 1\n"
         "Branch: "
         "long-long-long-long-long-long-long-long-long-long-long-long-long-long-long-long-long-"
         "long-long-long-long-long-long-long-long-long-long-long-long-long-name | From: words and "
         "words and words and words and words and words and words and words and words and words "
         "and words and words and words and words and words and words and words and words and "
         "words and words and … on main | Commits: 0\n"},
    };
    for (iz i = 0; i < countof(tips); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "git graphs' readouts: ", tips[i].name), ggtips(&a, tips[i].src), tips[i].want);
    }

    static struct { Str name; f32 width; Str src, want; } const cases[] = {
        {"two rows", 0,
         GIT "commit id: \"a\"\nbranch dev\ncommit id: \"b\"\ncheckout main\nmerge dev tag: \"v1\"",
         "chart 161x86 plot 0,0 161,86 any\n"
         "name \"Git graph, 2 branches: main, 2 commits; dev from main, 1 commit, merged into "
         "main\"\npath 8 56,39 56,65 56.4,67.8 57.7,70.3 59.7,72.3 62.2,73.6 65,74 91,74 w2 s1\n"
         "path 14 113,74 121,74 123.8,73.6 126.3,72.3 128.3,70.3 129.6,67.8 130,65 130,37 "
         "130.4,34.2 131.7,31.7 133.7,29.7 136.2,28.4 139,28 140,28 w2 s1\n"
         "path 2 67,28 140,28 w2 s0\nrect 45,17 67,39 r11 s0@0.18\nrect 45,17 67,39 r11 w1.6 s0\n"
         "text 56,28 \"a\" small center middle text\nrect 91,63 113,85 r11 s1@0.18\n"
         "rect 91,63 113,85 r11 w1.6 s1\ntext 102,74 \"b\" small center middle text\n"
         "circle 148,28 r8 s0@0.18\ncircle 148,28 r8 w2 s0\ncircle 148,28 r3.4 s0\n"
         "rect 136,1 160,13 r2 text@0.09\nrect 136,1 160,13 r2 w1 dim@0.8\n"
         "text 148,7 \"v1\" small center middle text\nrect 1,22 37,34 r4 s0@0.28\n"
         "text 7,28 \"main\" smallbold left middle text\nrect 61,48 91,60 r4 s1@0.28\n"
         "text 67,54 \"dev\" smallbold left middle text\n"
         "hit box 45,17 67,39 item 4 \"Commit: a | Branch: main\"\n"
         "hit box 91,63 113,85 item 7 \"Commit: b | Branch: dev\"\n"
         "hit box 140,20 156,36 item 10 \"Merge: dev into main | Tag: v1\"\n"
         "hit box 1,22 37,34 item 15 \"Branch: main | Commits: 2\"\n"
         "hit box 61,48 91,60 item 17 \"Branch: dev | From: a on main | Commits: 1 | Merged into: "
         "main\"\n"},
        {"labels, a cross and a cherry-pick", 0,
         GIT "commit \"Some words\"\nbranch dev\ncommit id: \"x\" msg: \"Others\" type: REVERSE\n"
         "checkout main\ncherry-pick id: \"x\"",
         "chart 161x109 plot 0,0 161,109 any\n"
         "name \"Git graph, 2 branches: main, 2 commits; dev from main, 1 commit\"\n"
         "path 8 52,32.5 52,74 52.4,76.8 53.7,79.3 55.7,81.3 58.2,82.6 61,83 82,83 w2 s1\n"
         "path 13 98,72 98,59 98.4,56.2 99.7,53.7 101.7,51.7 104.2,50.4 107,50 138,50 139.9,49.7 "
         "141.5,48.9 142.9,47.5 143.7,45.9 144,44 w1.6 dash4 s1\n"
         "poly 3 144,38 147.6,45 140.4,45 s1\npath 2 58.5,26 128,26 w2 s0\ncircle 52,26 r6.5 s0\n"
         "text 52,6 \"Some words\" small center middle text\nrect 82,72 114,94 r11 s1@0.18\n"
         "rect 82,72 114,94 r11 w1.6 s1\nseg 90.4,79.4 97.6,86.6 w2 s1\n"
         "seg 90.4,86.6 97.6,79.4 w2 s1\ntext 104,83 \"x\" small center middle text\n"
         "text 98,103 \"Others\" small center middle text\nrect 128,15 160,37 r11 s0@0.18\n"
         "rect 128,15 160,37 r11 w1.6 s0\npath 3 137.4,26.9 141.3,21.3 142.6,26.9 w1.2 s0\n"
         "circle 137.4,28.5 r2.3 s0\ncircle 142.6,28.5 r2.3 s0\n"
         "text 150,26 \"x\" small center middle dim\nrect 1.5,20 37.5,32 r4 s0@0.28\n"
         "text 7.5,26 \"main\" smallbold left middle text\nrect 57,57 87,69 r4 s1@0.28\n"
         "text 63,63 \"dev\" smallbold left middle text\n"
         "hit box 45.5,19.5 58.5,32.5 item 4 \"Message: Some words | Branch: main\"\n"
         "hit box 82,72 114,94 item 7 \"Commit: x | Message: Others | Branch: dev | Type: "
         "reverse\"\n"
         "hit box 128,15 160,37 item 13 \"Cherry-pick: x | From: dev | Message: Others | Branch: "
         "main\"\nhit box 1.5,20 37.5,32 item 18 \"Branch: main | Commits: 2\"\n"
         "hit box 57,57 87,69 item 20 \"Branch: dev | From: Some words on main | Commits: 1\"\n"},
        {"squares, without names and labels", 0,
         "%%{init: {'gitGraph': {'showBranches': false, 'showCommitLabel': false}}}%%\ngitGraph\n"
         "commit id: \"a\" type: HIGHLIGHT tag: \"v1\"\nbranch dev\nbranch b",
         "chart 39x125.5 plot 0,0 39,125.5 any\n"
         "name \"Git graph, 3 branches: main, 1 commit; dev from main, 0 commits; b from main, 0 "
         "commits\"\n"
         "path 8 13,35 13,109 13.4,111.8 14.7,114.3 16.7,116.3 19.2,117.6 22,118 38,118 w2 s2\n"
         "path 8 13,35 13,63 13.4,65.8 14.7,68.3 16.7,70.3 19.2,71.6 22,72 38,72 w2 s1\n"
         "rect 4,17 22,35 r3 s0@0.18\nrect 4,17 22,35 r3 w2 s0\nrect 8,21 18,31 r1 s0\n"
         "rect 1,1 25,13 r2 text@0.09\nrect 1,1 25,13 r2 w1 dim@0.8\n"
         "text 13,7 \"v1\" small center middle text\n"
         "hit box 4,17 22,35 item 3 \"Commit: a | Branch: main | Tag: v1 | Type: highlight\"\n"},
        {"a merge and a square with ids in them, and two tags", 0,
         GIT "commit id: \"a\" type: HIGHLIGHT tag: \"v1\" tag: \"v2\"\nbranch dev\n"
         "commit id: \"b\"\ncheckout main\nmerge dev id: \"m\"",
         "chart 161x101 plot 0,0 161,101 any\n"
         "name \"Git graph, 2 branches: main, 2 commits; dev from main, 1 commit, merged into "
         "main\"\npath 8 56,54 56,80 56.4,82.8 57.7,85.3 59.7,87.3 62.2,88.6 65,89 91,89 w2 s1\n"
         "path 14 113,89 117,89 119.8,88.6 122.3,87.3 124.3,85.3 125.6,82.8 126,80 126,52 "
         "126.4,49.2 127.7,46.7 129.7,44.7 132.2,43.4 135,43 136,43 w2 s1\n"
         "path 2 67,43 136,43 w2 s0\nrect 45,32 67,54 r3 s0@0.42\nrect 45,32 67,54 r3 w2.6 s0\n"
         "text 56,43 \"a\" small center middle text\nrect 44,16 68,28 r2 text@0.09\n"
         "rect 44,16 68,28 r2 w1 dim@0.8\ntext 56,22 \"v1\" small center middle text\n"
         "rect 44,1 68,13 r2 text@0.09\nrect 44,1 68,13 r2 w1 dim@0.8\n"
         "text 56,7 \"v2\" small center middle text\nrect 91,78 113,100 r11 s1@0.18\n"
         "rect 91,78 113,100 r11 w1.6 s1\ntext 102,89 \"b\" small center middle text\n"
         "rect 136,32 160,54 r11 s0@0.18\nrect 136,32 160,54 r11 w1.6 s0\n"
         "rect 139,35 157,51 r8 w1.2 s0\ntext 148,43 \"m\" small center middle text\n"
         "rect 1,37 37,49 r4 s0@0.28\ntext 7,43 \"main\" smallbold left middle text\n"
         "rect 61,63 91,75 r4 s1@0.28\ntext 67,69 \"dev\" smallbold left middle text\n"
         "hit box 45,32 67,54 item 4 \"Commit: a | Branch: main | Tags: v1, v2 | Type: "
         "highlight\"\nhit box 91,78 113,100 item 13 \"Commit: b | Branch: dev\"\n"
         "hit box 136,32 160,54 item 16 \"Merge: dev into main | Commit: m\"\n"
         "hit box 1,37 37,49 item 19 \"Branch: main | Commits: 2\"\n"
         "hit box 61,63 91,75 item 21 \"Branch: dev | From: a on main | Commits: 1 | Merged into: "
         "main\"\n"},
        {"down", 0, "gitGraph TB:\ncommit id: \"a\" msg: \"Some words\" tag: \"v1\"\nbranch dev\n"
         "commit \"Others\"\ncheckout main\nmerge dev\ncherry-pick id: \"Others\"",
         "chart 178x142 plot 0,0 178,142 any\n"
         "name \"Git graph, 2 branches: main, 3 commits; dev from main, 1 commit, merged into "
         "main\"\n"
         "path 13 12,48 12,53 12.4,55.8 13.7,58.3 15.7,60.3 18.2,61.6 21,62 39,62 41.8,62.4 "
         "44.3,63.7 46.3,65.7 47.6,68.2 48,71 w2 s1\n"
         "path 8 48,90.5 48,97 47.6,99.8 46.3,102.3 44.3,104.3 41.8,105.6 39,106 20,106 w2 s1\n"
         "path 12 41.5,84 39.8,84.3 38.3,85.1 37.1,86.3 36.3,87.8 36,89.5 36,121 35.6,123.5 "
         "34.5,125.7 32.7,127.5 30.5,128.6 28,129 w1.6 dash4 s1\n"
         "poly 3 22,129 29,125.4 29,132.6 s1\npath 2 12,8 12,26 w2 s0\npath 2 48,71 48,77.5 w2 s1\n"
         "path 2 12,48 12,98 w2 s0\npath 2 12,114 12,120 w2 s0\nrect 1,26 23,48 r11 s0@0.18\n"
         "rect 1,26 23,48 r11 w1.6 s0\ntext 12,37 \"a\" small center middle text\n"
         "text 69,37 \"Some words\" small left middle text\nrect 137,31 161,43 r2 text@0.09\n"
         "rect 137,31 161,43 r2 w1 dim@0.8\ntext 149,37 \"v1\" small center middle text\n"
         "circle 48,84 r6.5 s1\ntext 69,84 \"Others\" small left middle text\n"
         "circle 12,106 r8 s0@0.18\ncircle 12,106 r8 w2 s0\ncircle 12,106 r3.4 s0\n"
         "text 69,106 \"merge dev\" small left middle dim\ncircle 12,129 r9 s0@0.18\n"
         "circle 12,129 r9 w1.6 s0\npath 3 9.4,129.9 13.3,124.3 14.6,129.9 w1.2 s0\n"
         "circle 9.4,131.6 r2.3 s0\ncircle 14.6,131.6 r2.3 s0\n"
         "text 69,129 \"cherry-pick Others\" small left middle dim\nrect 67,6 103,18 r4 s0@0.28\n"
         "text 73,12 \"main\" smallbold left middle text\nrect 67,56 97,68 r4 s1@0.28\n"
         "text 73,62 \"dev\" smallbold left middle text\n"
         "hit box 1,26 23,48 item 9 \"Commit: a | Message: Some words | Branch: main | Tag: v1\"\n"
         "hit box 41.5,77.5 54.5,90.5 item 15 \"Message: Others | Branch: dev\"\n"
         "hit box 4,98 20,114 item 18 \"Merge: dev into main\"\n"
         "hit box 3,120 21,138 item 22 \"Cherry-pick: Others | From: dev | Branch: main\"\n"
         "hit box 67,6 103,18 item 27 \"Branch: main | Commits: 3\"\n"
         "hit box 67,56 97,68 item 29 \"Branch: dev | From: a on main | Commits: 1 | Merged into: "
         "main\"\n"},
        {"up", 0, "gitGraph BT:\ncommit\nbranch dev\ncommit id: \"b\"\ncheckout main\nmerge dev",
         "chart 117x118 plot 0,0 117,118 any\n"
         "name \"Git graph, 2 branches: main, 2 commits; dev from main, 1 commit, merged into "
         "main\"\n"
         "path 13 9,77.5 9,71 9.4,68.2 10.7,65.7 12.7,63.7 15.2,62.4 18,62 28,62 30.8,61.6 "
         "33.3,60.3 35.3,58.3 36.6,55.8 37,53 w2 s1\n"
         "path 8 37,26 37,21 36.6,18.2 35.3,15.7 33.3,13.7 30.8,12.4 28,12 17,12 w2 s1\n"
         "path 2 9,110 9,90.5 w2 s0\npath 2 37,53 37,48 w2 s1\npath 2 9,77.5 9,20 w2 s0\n"
         "circle 9,84 r6.5 s0\nrect 26,26 48,48 r11 s1@0.18\nrect 26,26 48,48 r11 w1.6 s1\n"
         "text 37,37 \"b\" small center middle text\ncircle 9,12 r8 s0@0.18\ncircle 9,12 r8 w2 s0\n"
         "circle 9,12 r3.4 s0\ntext 62,12 \"merge dev\" small left middle dim\n"
         "rect 60,100 96,112 r4 s0@0.28\ntext 66,106 \"main\" smallbold left middle text\n"
         "rect 60,56 90,68 r4 s1@0.28\ntext 66,62 \"dev\" smallbold left middle text\n"
         "hit box 2.5,77.5 15.5,90.5 item 5 \"Commit: no id | Branch: main\"\n"
         "hit box 26,26 48,48 item 7 \"Commit: b | Branch: dev\"\n"
         "hit box 1,4 17,20 item 10 \"Merge: dev into main\"\n"
         "hit box 60,100 96,112 item 13 \"Branch: main | Commits: 2\"\n"
         "hit box 60,56 90,68 item 15 \"Branch: dev | From: main | Commits: 1 | Merged into: "
         "main\"\n"},
        {"smaller, with a title", 40,
         "---\ntitle: T\n---\ngitGraph\ncommit id: \"a\"\nbranch dev\ncommit id: \"b\"",
         "chart 40x39.1 plot 0,0 40,39.1\nname \"T\"\n"
         "path 8 24.3,18.7 24.3,30 24.5,31.2 25.1,32.3 26,33.2 27.1,33.7 28.3,33.9 29.6,33.9 w0.9 "
         "s1\nrect 19.6,9.1 29.1,18.7 r4.8 s0@0.18\nrect 19.6,9.1 29.1,18.7 r4.8 w0.7 s0\n"
         "text 24.3,13.9 \"a\" small x0.43 center middle text\n"
         "rect 29.6,29.1 39.1,38.7 r4.8 s1@0.18\nrect 29.6,29.1 39.1,38.7 r4.8 w0.7 s1\n"
         "text 34.3,33.9 \"b\" small x0.43 center middle text\n"
         "rect 0.4,11.3 16.1,16.5 r1.7 s0@0.28\n"
         "text 3,13.9 \"main\" smallbold x0.43 left middle text\n"
         "rect 26.5,22.6 39.6,27.8 r1.7 s1@0.28\n"
         "text 29.1,25.2 \"dev\" smallbold x0.43 left middle text\n"
         "text 0.4,3 \"T\" bold x0.43 left middle text\n"
         "hit box 19.6,9.1 29.1,18.7 item 2 \"Commit: a | Branch: main\"\n"
         "hit box 29.6,29.1 39.1,38.7 item 5 \"Commit: b | Branch: dev\"\n"
         "hit box 0.4,11.3 16.1,16.5 item 7 \"Branch: main | Commits: 1\"\n"
         "hit box 26.5,22.6 39.6,27.8 item 9 \"Branch: dev | From: a on main | Commits: 1\"\n"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "git graphs drawn: ", cases[i].name),
               dgscenestr(&a, cases[i].src, cases[i].width), cases[i].want);
    }

    // From left to right while there is room for it, else a log if that is
    // larger, and never the other way round
    #define FLOW "commit id: \"init\"\nbranch dev\ncommit msg: \"Add the parser\"\n" \
                 "commit msg: \"Read its settings from the file that was named\"\ncheckout main\n" \
                 "branch hotfix\ncommit id: \"fix1\" msg: \"Fix the crash\"\ncheckout main\n" \
                 "merge hotfix tag: \"v1.0.1\"\ncheckout dev\ncherry-pick id: \"fix1\"\n" \
                 "checkout main\nmerge dev tag: \"v1.1.0\"\n"
    #define THREE GIT "commit\nbranch dev\ncommit msg: \"Some words\"\nbranch fix\n" \
                      "commit msg: \"Others\"\ncheckout main\ncommit msg: \"Last\""
    #define SEVEN "commit\ncommit\ncommit\ncommit\ncommit\ncommit\ncommit\n"
    #define PAR "%%{init: {'gitGraph': {'parallelCommits': true}}}%%\n"
    Str words = "some words that are said about it, some words that are said about it, some words "
                "that are said about it, and more of them";
    Arena  perm = t->perm;
    Buf    many(&perm, 1<<10);
    Buf    says(&perm, 1<<10);
    Buf    each(&perm, 1<<10);
    print(&many, GIT);
    for (i32 i = 0; i < 60; i++) {
        print(&many, "commit\n");
    }
    print(&says, GIT "commit msg: \"");
    print(&says, words);
    print(&says, "\"");
    print(&each, PAR GIT "commit\n");
    for (i32 i = 0; i < 27; i++) {
        print(&each, i%9==0 ? Str("checkout main\ncheckout -b b") : Str("commit\n"));
        print(&each, i%9==0 ? istr(&perm, (i64)i) : Str(""));
        print(&each, i%9==0 ? Str("\n") : Str(""));
    }
    Str beside = finish(&each);
    Str lots = finish(&many);
    Str one  = finish(&says);
    struct { Str name, src; f32 width, height; Str want; } const sizes[] = {
        {"as it wants",                   GIT FLOW, 0,    0,   "428x187 any"},
        {"in all the room",               GIT FLOW, 4000, 0,   "428x187 any"},
        {"in as much as it wants",        GIT FLOW, 428,  0,   "428x187 any"},
        {"in a little less",              GIT FLOW, 420,  0,   "420x187"},
        {"in too little",                 GIT FLOW, 380,  0,   "303x248 log"},
        {"a log with less",               GIT FLOW, 300,  0,   "293x258 log"},
        {"a log that is smaller",         GIT FLOW, 200,  0,   "200x231.3 log x0.8"},
        {"a log that is much smaller",    GIT FLOW, 60,   0,   "60x69.4 log x0.24"},
        {"by a height",                   GIT FLOW, 700,  300, "428x187 any"},
        {"smaller, by a height",          GIT FLOW, 300,  300, "300x131.1 x0.7"},
        {"much smaller, by a height",     GIT FLOW, 700,  60,  "137.3x60 x0.32"},
        {"a log asked for",               "gitGraph TB:\n" FLOW, 0,    0,   "441x240 log any"},
        {"a log asked for, in all",       "gitGraph TB:\n" FLOW, 4000, 0,   "441x240 log any"},
        {"a log asked for, with less",    "gitGraph TB:\n" FLOW, 300,  0,   "293x258 log"},
        {"a log asked for, by a height",  "gitGraph BT:\n" FLOW, 700,  300, "441x240 log any"},
        {"many words, as it wants",       one,  0,    0,   "396x54 log any"},
        {"many words, in all",            one,  4000, 0,   "396x54 log any"},
        {"many words, with less",         one,  300,  0,   "270x64 log"},
        {"many words, by a height",       one,  700,  200, "396x54 log any"},
        {"three rows",                    THREE, 0,   0,   "203x140.5 any"},
        {"three rows, with less",         THREE, 130, 0,   "122x150.5"},
        {"three rows, a little smaller",  THREE, 116, 0,   "116x144.3 x0.96"},
        {"three rows, in too little",     THREE, 90,  0,   "90x111.9 x0.74"},
        {"a long name",                   GIT "commit\nbranch feature/of-20-letters\ncommit", 0, 0, "196x61.5 any"},
        {"a long name, with less",        GIT "commit\nbranch feature/of-20-letters\ncommit", 150, 0, "136x62.5"},
        {"in parallel",                   PAR GIT FLOW, 0, 0, "373x187 any"},
        {"cherry-picks in parallel",
         PAR GIT "commit id: \"a\"\nbranch dev\ncommit id: \"b\"\ncommit\ncommit\ncommit\ncheckout main\n"
         "commit id: \"c\"\ncheckout dev\ncherry-pick id: \"c\"\ncheckout main\ncherry-pick id: \"b\"\ncommit",
         0, 0, "303x88 any"},
        {"many in parallel",              beside, 0,   0,  "427.5x153.5 any"},
        {"many in parallel, with less",   beside, 250, 0,  "248.5x153.5"},
        {"many in parallel, in too little", beside, 150, 0, "130x640 log"},
        {"a row",                         GIT SEVEN SEVEN, 350, 0, "350x15.1 x0.98"},
        {"a row, a little smaller",       GIT SEVEN SEVEN, 330, 0, "330x14.3 x0.92"},
        {"a row, in too little",          GIT SEVEN SEVEN, 300, 0, "64x332 log"},
        {"many commits, as it wants",     lots, 0,    0,   "2773.5x15.5 any"},
        {"many commits, in all",          lots, 4000, 0,   "2773.5x15.5 any"},
        {"many commits, with less",       lots, 1200, 0,   "64x1344 log"},
        {"many commits, in very little",  lots, 30,   0,   "30x630 log x0.47"},
        {"a commit, in enough",           GIT "commit", 60, 0, "59.5x15.5 any"},
        {"a commit, with less",           GIT "commit", 20, 0, "20x5.2 x0.34"},
    };
    #undef FLOW
    #undef THREE
    #undef SEVEN
    #undef PAR
    for (iz i = 0; i < countof(sizes); i++) {
        Arena a = perm;
        expect(t, concat(&a, "git graphs' size: ", sizes[i].name),
               ggsize(&a, sizes[i].src, sizes[i].width, sizes[i].height), sizes[i].want);
    }
}

// Text as large as the height that is its context.
static f32 gglettered(void *ctx, i32, f32 scale, Str s)
{
    f32 h = *(f32 *)ctx;
    return 0.45f*h*scale * (f32)chartcount(s);
}

static void test_gitgraphrules(Test *t)
{
    static struct { Str name, src; } const cases[] = {
        {"a cherry-pick from where a branch begins",
         GIT "commit id: \"a\"\nbranch dev\ncommit id: \"b\"\nbranch rel\ncommit\n"
         "cherry-pick id: \"b\"\ncherry-pick id: \"a\"\ncheckout main\n"
         "cherry-pick id: \"b\" msg: \"Taken\""},
        {"a cherry-pick to where a branch begins",
         GIT "commit id: \"a\" msg: \"Some words about it\"\nbranch dev\ncommit\n"
         "cherry-pick id: \"a\"\nbranch rel\ncommit\ncheckout main\ncherry-pick id: \"a\"\n"
         "branch x\ncommit \"And others\""},
        {"a merge's line before the next commit",
         GIT "commit\nbranch dev\ncommit \"Some words about it\"\ncheckout main\nmerge dev\n"
         "checkout dev\ncommit \"And some about this one\"\ncheckout main\nmerge dev\ncommit"},
        {"branches one after the other",
         GIT "commit\nbranch a\ncommit \"Some words about it\"\ncheckout main\nmerge a\nbranch b\n"
         "commit \"And some about this one\"\ncheckout main\nmerge b\nbranch c\ncommit\n"
         "checkout main\nmerge c"},
        {"branches from one commit, one merged before",
         GIT "commit\nbranch base\nbranch a\ncommit\ncheckout main\nmerge a\ncheckout base\n"
         "branch b\ncommit\ncheckout main\nmerge b"},
        {"a merge first",
         GIT "branch dev\ncommit \"Some words about it\"\ncheckout main\nmerge dev\ncommit\n"
         "branch fix\ncommit\ncheckout main\nmerge fix"},
        {"branches without commits",
         "gitGraph TB:\ncommit\nbranch dev\nbranch feature\nbranch other\ncommit\ncheckout dev\n"
         "commit\ncheckout feature\ncheckout main\nmerge feature\nmerge dev"},
        {"branches merged before they have commits",
         GIT "commit\nbranch a\nbranch b\ncommit\nbranch c\ncheckout main\nmerge a\nmerge c\n"
         "merge b\ncommit"},
        {"many merged between two commits",
         GIT "commit \"Some words\"\nbranch a\nbranch b\nbranch c\ncommit\ncheckout a\ncommit\n"
         "checkout main\nmerge a\nmerge b\nmerge c\ncommit \"Others\""},
        {"a label at the edge",
         "%%{init: {'gitGraph': {'showBranches': false}}}%%\ngitGraph\ncommit id: \"c1\"\n"
         "branch a order: 2\ncommit id: \"c5\"\nbranch b\ncherry-pick id: \"c1\"\n"
         "cherry-pick id: \"c5\"\n"
         "merge a msg: \"Packages and templates a release will need, notes and all that "
         "accompany\""},
        {"a cherry-pick along its own row",
         GIT "commit\ncommit id: \"b\"\ncommit id: \"words that are long\"\ncherry-pick id: \"b\""},
        {"names in rows without commits",
         GIT "checkout -b a\nbranch b\nbranch c/with-a-long-name\nbranch d\nbranch e\n"
         "checkout -b f\ncommit\ncommit\nbranch g\nbranch h\ncheckout -b i\n"
         "switch c/with-a-long-name\nbranch j-is-longer\ncommit"},
        {"names of two rows between them",
         GIT "branch a order: 1\ncommit\nbranch b\nbranch c-is-longer"},
        {"three cherry-picks one after the other",
         GIT "commit id: \"a\"\nswitch b-is-longer\ncommit id: \"b\"\ncherry-pick id: \"b\"\n"
         "cherry-pick id: \"a\"\ncherry-pick id: \"a\""},
        {"rows that aren't free",
         "gitGraph TB:\ncommit id: \"a\"\ncommit id: \"b\"\nbranch c\ncherry-pick id: \"a\"\n"
         "branch d\ncherry-pick id: \"b\"\ncommit\ncommit\nbranch e\ncommit"},
        {"wide tags",
         GIT "commit id: \"a\"\ncommit id: \"b\" tag: \"v1.0.0\"\ncommit tag: \"v2.0.0-rc.1\"\n"
         "branch dev\ncommit id: \"c\" tag: \"v2.0.0-rc1\"\ncommit id: \"d\" tag: \"v2.0.0-rc.2\"\n"
         "commit\ncommit id: \"e\""},
        {"wide tags beside a merge",
         GIT "commit id: \"a\"\ncommit id: \"b\" tag: \"v1.0.0\"\ncommit tag: \"v2.0.0-rc.1\"\n"
         "branch dev\ncommit id: \"c\" tag: \"v2.0.0-rc1\"\nmerge main\n"
         "commit id: \"d\" tag: \"v2.0.0-rc.2\"\ncommit\ncommit id: \"e\""},
        {"a cherry-pick of a square where a branch begins",
         GIT "commit\ncommit\ncommit id: \"sq\" type: HIGHLIGHT\nbranch dev\ncherry-pick id: \"sq\""},
        {"a branch without commits, merged, beside others",
         GIT "commit\nbranch a\ncommit\nbranch b\ncommit\nbranch c\nbranch d\ncommit\n"
         "checkout main\nmerge c\nmerge b"},
        {"a label between two lines",
         GIT "branch dev\ncheckout -b fix\n"
         "commit \"Some words that are said about this commit here, which are many, and some more "
         "words of the same kind as those\"\ncommit id: \"c7\"\nbranch rel\n"
         "cherry-pick id: \"c7\"\nbranch x\ncommit"},
        {"a high name on the first line",
         "%%{init: {'gitGraph': {'mainBranchName': 'the branch of all that will be released some "
         "day, but for what is not ready'}}}%%\ngitGraph\ncommit\ncommit"},
        {"a high name on the last line",
         GIT "branch "
         "the-branch-of-all-that-will-be-released-some-day-but-for-what-is-not-ready-yet\n"
         "commit\ncheckout main\ncommit"},
        {"tags after words in lines",
         "gitGraph TB:\n"
         "commit msg: \"Some words that are said about this commit here, and some more of those\" "
         "tag: \"v1.0\" tag: \"latest\" tag: \"release/2026\"\nbranch dev\n"
         "commit id: \"0f1e2d3c4b5a\" msg: \"Words\" tag: \"v2\"\n"
         "commit id: \"words that are long, for an id\" msg: \"and those of a message here\""},
        {"a cherry-pick's head beside words",
         GIT "commit id: \"a\"\nbranch dev\ncommit \"Some words about it\"\n"
         "commit id: \"b\" msg: \"And others\"\ncheckout main\ncherry-pick id: \"b\"\n"
         "checkout dev\ncherry-pick id: \"a\" msg: \"Taken here\"\ncommit \"Some words about it\"\n"
         "commit \"And others here\""},
        {"cherry-picks that run beside others",
         GIT "commit id: \"a\"\ncommit id: \"b\"\nbranch r1\ncheckout main\nbranch r2\n"
         "cherry-pick id: \"a\"\ncherry-pick id: \"b\"\ncheckout r1\ncherry-pick id: \"a\"\n"
         "cherry-pick id: \"b\"\ncheckout main\ncommit id: \"c\"\ncheckout r2\n"
         "cherry-pick id: \"c\"\ncheckout r1\ncherry-pick id: \"c\""},
        {"cherry-picks both ways",
         GIT "commit id: \"a\"\nbranch dev\ncommit id: \"b\"\ncheckout main\n"
         "cherry-pick id: \"b\"\ncheckout dev\ncherry-pick id: \"a\"\ncherry-pick id: \"b\"\n"
         "checkout main\ncherry-pick id: \"a\"\nbranch rel\ncherry-pick id: \"b\"\n"
         "cherry-pick id: \"a\""},
        {"cherry-picks of merges and of cherry-picks",
         "gitGraph TB:\ncommit id: \"a\"\nbranch dev\ncommit id: \"b\"\ncheckout main\n"
         "merge dev id: \"m\"\nbranch rel\ncherry-pick id: \"m\" msg: \"First\"\ncheckout dev\n"
         "cherry-pick id: \"First\" msg: \"Second\"\ncheckout main\ncherry-pick id: \"Second\""},
        {"tags between two rows",
         GIT "commit id: \"a\"\nbranch dev\ncommit id: \"b\" tag: \"v1.0\" tag: \"latest\"\n"
         "branch rel\ncommit id: \"c\" tag: \"v2.0\"\ncheckout dev\n"
         "commit id: \"d\" tag: \"nightly\"\ncherry-pick id: \"c\"\ncheckout rel\nmerge dev"},
        {"labels under a name",
         GIT "commit\nbranch dev\ncommit \"Some words about it\"\nbranch feature/of-some-kind\n"
         "commit \"Some more of them\"\ncheckout dev\ncommit \"And others\"\n"
         "merge feature/of-some-kind"},
        {"a label beside a line, and the next that is beside one",
         GIT "commit id: \"c2\" msg: \"abcdefghi a a ab abc\"\n"
         "commit id: \"c3\" msg: \"abcdefgh\"\ncherry-pick id: \"c2\"\ncherry-pick id: \"c3\""},
        {"labels beside two lines",
         GIT "commit \"vabcdefghi\"\n"
         "commit \"abcdefg abcdef\" tag: \"vabcdefghij abc\" tag: \"vabcdefghi abcde\"\n"
         "commit id: \"c2\" \"abcdefghi a a ab abc\"\ncommit id: \"c3\" \"abcdefgh\"\n"
         "cherry-pick \"c2\"\ncommit id: \"3f9c2d1 abcde\"\ncherry-pick \"c3\""},
        {"a label beside a cherry-pick from its row, and the next commit",
         GIT "commit id: \"init\"\ncommit id: \"fix\" msg: \"Fix the login form\"\n"
         "commit id: \"docs\"\ncommit id: \"revert\"\ncherry-pick id: \"fix\"\n"
         "commit id: \"ship\""},
        {"a tag beside a line, and the next commit, which is wide",
         GIT "commit id: \"3-abcdef\" tag: \"nightly-2026-12-28\"\nbranch feature\ncheckout main\n"
         "commit id: \"4-abcdef\"\ncheckout feature\ncommit id: \"6-abcdef\"\ncheckout main\n"
         "merge feature"},
        {"a label beside a line that begins there",
         GIT "commit id: \"Initial commit\"\nbranch develop\n"
         "commit id: \"Refactor the session store\"\nbranch fix\ncheckout develop\ncommit\n"
         "checkout fix\ncommit id: \"Fix race\"\ncheckout develop\nmerge fix"},
        {"a label beside a line, and the next commit",
         GIT "commit msg: \"Initial commit\"\nbranch develop\ncommit msg: \"Start\"\n"
         "branch feature\ncommit msg: \"Login page\"\ncheckout develop\n"
         "merge feature msg: \"Merge the login page\"\ncommit\ncommit\ncheckout main\n"
         "merge develop"},
        {"names under names",
         GIT "commit\nbranch dev\nbranch other\ncommit\ncheckout main\ncommit\ncheckout dev\ncommit"},
        {"in the order given",
         GIT "commit\nbranch a order: 3\ncommit\nbranch b order: -1\ncommit id: \"x\"\n"
         "branch c order: 1\ncommit\ncheckout main\nmerge a\nmerge b\nmerge c\ncheckout a\n"
         "cherry-pick id: \"x\""},
        {"in parallel",
         "%%{init: {'gitGraph': {'parallelCommits': true}}}%%\ngitGraph\ncommit id: \"a\"\n"
         "branch dev\ncommit\ncommit\ncommit\ncheckout main\ncommit\nbranch b\n"
         "cherry-pick id: \"a\"\ncheckout dev\nmerge main\ncheckout b\nmerge dev"},
        {"cherry-picks both ways in parallel",
         "%%{init: {'gitGraph': {'parallelCommits': true}}}%%\ngitGraph\ncommit id: \"init\"\n"
         "branch develop\ncommit id: \"a\"\ncommit id: \"b\"\ncommit id: \"c\"\ncommit id: \"d\"\n"
         "commit id: \"e\"\ncheckout main\ncommit id: \"fix\"\ncheckout develop\n"
         "cherry-pick id: \"fix\"\ncheckout main\ncherry-pick id: \"a\"\ncommit id: \"ship\"\n"
         "merge develop"},
        {"cherry-picks in parallel",
         "%%{init: {'gitGraph': {'parallelCommits': true, 'mainBranchOrder': 3}}}%%\ngitGraph\n"
         "branch next\ncommit id: \"a\"\ncheckout main\ncommit id: \"b\"\ncommit id: \"c\"\n"
         "commit id: \"d\"\ncherry-pick id: \"a\"\nbranch dev\ncherry-pick id: \"b\"\n"
         "cherry-pick id: \"c\"\ncherry-pick id: \"d\"\ncherry-pick id: \"b\""},
        {"a merge in parallel, after what it brings",
         "%%{init: {'gitGraph': {'parallelCommits': true}}}%%\ngitGraph\ncommit\nbranch dev\n"
         "commit\ncommit\ncheckout main\nmerge dev"},
        {"squares and crosses",
         GIT "commit type: HIGHLIGHT\nbranch dev\ncommit type: REVERSE\n"
         "commit id: \"sq\" type: HIGHLIGHT\ncheckout main\nmerge dev type: HIGHLIGHT\n"
         "merge dev id: \"x\" type: REVERSE\ncherry-pick id: \"sq\"\ncheckout dev\n"
         "cherry-pick id: \"x\""},
        {"up the page",
         "gitGraph BT:\n"
         "commit id: \"a\" msg: \"Some words that are said about this commit here, and more\" "
         "tag: \"v1\"\nbranch dev\ncommit id: \"b\"\ncheckout main\ncommit\nmerge dev\nbranch rel\n"
         "cherry-pick id: \"b\"\ncherry-pick id: \"a\""},
        {"more branches than have a row each",
         GIT "commit\nbranch b0\ncommit\ncheckout main\nbranch b1\ncommit\ncheckout main\n"
         "branch b2\ncommit\ncheckout main\nbranch b3\ncommit\ncheckout main\nbranch b4\n"
         "commit\ncheckout main\nbranch b5\ncommit\ncheckout main\nbranch b6\ncommit\n"
         "checkout main\nbranch b7\ncommit\ncheckout main\nbranch b8\ncommit\ncheckout main\n"
         "branch b9\ncommit\ncheckout main\ncommit"},
        {"no names and no labels",
         "%%{init: {'gitGraph': {'showBranches': false, 'showCommitLabel': false}}}%%\ngitGraph\n"
         "commit id: \"a\" tag: \"v1\"\nbranch dev\nbranch b\ncommit\ncherry-pick id: \"a\"\n"
         "checkout main\nmerge b\nmerge dev"},
        {"a branch without commits at the end", "gitGraph TB:\ncommit\nbranch dev"},
        {"a branch without commits at the top",
         "gitGraph BT:\ncommit\nbranch dev-of-a-name-in-two-lines"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a    = t->perm;
        Str   name = concat(&a, "git graphs: ", cases[i].name);
        dgheld(t, a, DGC_GIT, name, cases[i].src);
    }

    // Marks with ids in them, by how high text is
    Arena        a   = t->perm;
    Str          why = {};
    f32          h   = 0;
    ChartMeasure m   = chartfixed();
    Str          src = GIT "commit id: \"a\"\nbranch dev\ncommit id: \"bcdefg\"\n"
                           "commit id: \"hi\" type: REVERSE\ncherry-pick id: \"a\"\ncheckout main\n"
                           "commit id: \"jkl\" type: HIGHLIGHT\nmerge dev id: \"m\"\n"
                           "merge dev id: \"nop\" type: REVERSE\ncherry-pick id: \"bcdefg\"";
    Diagram     *d   = diagramparse(&a, t->room, src, &why);
    m.width = gglettered;
    m.ctx   = &h;
    for (h = 6; h <= 60; h++) {
        for (i32 i = 0; i < countof(m.lineh); i++) {
            m.lineh[i] = h;
        }
        for (i32 i = 0; i < 2; i++) {
            Arena      p     = a;
            f32        width = i ? 400.0f : 0;
            ChartScene r     = diagramscene(&p, t->room, d, width, 1, &m);
            Str        bad   = r.why.len ? r.why : dgcheck(&p, &r, &m, 0);
            bad = bad.len ? bad : dgcgit(&p, d, &r, &m, width, 1);
            expect(t, concat(&p, "git graphs' marks, text as high as ", istr(&p, (i64)h)), bad, "");
        }
    }
}

static void test_gitgraphlimits(Test *t)
{
    Str large = "not drawn: too large to draw\n";
    static struct { Str name, head, line; i32 n; Str end; b32 large; } const cases[] = {
        {"commits",             GIT, "commit\n", 1000, "", 0},
        {"commits, one more",   GIT, "commit\n", 1001, "", 1},
        {"commits down",        "gitGraph TB:\n", "commit id: \"%\" msg: \"^\"\n", 100, "", 0},
        {"branches",            GIT "commit\n", "branch b%\n", 199, "", 0},
        {"branches, one more",  GIT "commit\n", "branch b%\n", 200, "", 1},
        {"branches with commits", GIT "commit\n", "branch b%\ncommit\n", 199, "", 0},
        {"branches of old",     GIT "commit\n", "branch b\ncommit\ncheckout main\nmerge b\n", 199, "", 0},
        {"branches of old, one more", GIT "commit\n", "branch b\ncommit\ncheckout main\nmerge b\n", 200, "", 1},
        {"tags",                GIT "commit", " tag: \"%\"", 2000, "", 0},
        {"tags, one more",      GIT "commit", " tag: \"%\"", 2001, "", 1},
        {"tags of all",         GIT, "commit tag: \"a\" tag: \"b\"\n", 1000, "", 0},
        {"merges",              GIT "commit\nbranch b\ncommit\ncheckout main\n", "merge b\n", 998, "", 0},
        {"cherry-picks",        GIT "commit id: \"a\"\n", "cherry-pick id: \"a\"\n", 999, "", 0},
        {"cherry-picks of all", GIT "commit id: \"0\"\nbranch b\n",
         "commit id: \"c%\"\ncheckout main\ncherry-pick id: \"c%\"\ncheckout b\n", 499, "", 0},
        {"checkouts",           GIT "commit\nbranch b\n", "checkout main\ncheckout b\n", 1900, "", 0},
        {"branches again",      GIT "commit\n", "branch b\n", 5000, "", 0},
        {"branches from others", GIT "commit\n", "branch b% from main\ncommit\n", 199, "", 0},
        {"semicolons",          GIT "commit", ";", 49900, "", 0},
        {"commas",              GIT "commit \"a\"", ",", 49900, "", 0},
        {"titles",              GIT "commit", ";title a", 6000, "", 0},
        {"dashes",              GIT "commit msg: ", "- ", 24000, "", 0},
        {"backslashes",         GIT "commit \"", "^", 400, "\"", 0},
        {"quotes",              GIT "commit msg: ", "a'b ", 12000, "", 0},
        {"keys",                GIT "commit msg: ", "id-", 16000, "", 0},
        {"ands",                GIT "commit \"", "&amp;", 9900, "\"", 0},
        {"names",               GIT "commit\n", "branch b%^\n", 199, "", 0},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        Str   r = plotmany(&a, t->room, cases[i].head, cases[i].line, cases[i].n, cases[i].end);
        expect(t, concat(&a, "git graphs' limit: ", cases[i].name), r, cases[i].large ? large : Str(""));
    }
    // Cherry-picks don't each keep all of a long id
    Arena a   = t->perm;
    Str   why = {};
    Buf   b(&a, 1<<16);
    print(&b, GIT "commit tag: \"t\" id: \"");
    for (i32 i = 0; i < 20000; i++) {
        putbyte(&b, 'x');
    }
    print(&b, "\"\n");
    for (i32 i = 0; i < 900; i++) {
        print(&b, "cherry-pick t\n");
    }
    Str src = finish(&b);
    iz  was = a.end - a.beg;
    diagramparse(&a, t->room, src, &why);
    b32 few = was - (a.end - a.beg) < 1<<20;
    expect(t, "git graphs' limit: cherry-picks of a long id", why.len ? why : few ? Str("small") : "large", "small");

    plotsmall(t, "git graph", "---\ntitle: x y z\n---\n" GIT "commit id: \"a\" tag: \"v1\"\nbranch dev\n"
                              "commit \"Words of it\" type: REVERSE\ncheckout main\nmerge dev\n"
                              "cherry-pick id: \"Words of it\"\nbranch b order: 1\naccDescr: x");
    plotlong(t, "git graph, a long message", GIT "commit msg: \"", "\"\ncommit");
}
