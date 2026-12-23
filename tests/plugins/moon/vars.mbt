///|
/// moon: values of every kind that MoonBit has on Wasm's GC heap, for the
/// debugger's tests (dwarfvars_test.cpp), which know the lines here by the
/// names in their comments. Its debug build has a source map, and names
/// for its locals and types, but no more debug info than that.
priv struct Point {
  x : Int
  y : Int
}

///|
/// The same type as Point to WebAssembly
priv struct Size {
  w : Int
  h : Int
}

///|
/// Circle and Square are the same type there too, and both that of any
/// other enum's constructor of an integer
priv enum Shape {
  Circle(Int)
  Square(Int)
  Rect(w~ : Int, h~ : Int)
  Named(String)
  Empty
}

///|
priv struct Node {
  value : Int
  next : Node?
}

///|
priv struct Person {
  name : String
  age : Int
  tags : Array[String]
  at : (Int, String)
}

///|
let primes : FixedArray[Int] = [2, 3, 5, 7]

///|
#unsafe_skip_stub_check
#borrow(dst)
fn input(dst : FixedArray[Byte], cap : Int) -> Int = "prospero" "input"

///|
#unsafe_skip_stub_check
#borrow(src)
fn reply(src : Bytes, len : Int) -> Int = "prospero" "reply"

///|
/// Whether the call is of the tool crash, by its JSON
fn crashes(call : FixedArray[Byte]) -> Bool {
  let name = b"\"crash\""
  let mut seen = 0
  for byte in call {
    seen = if byte == name[seen] { seen + 1 } else if byte == name[0] { 1 } else { 0 }
    if seen == name.length() {
      return true
    }
  }
  false
}

///|
fn area(shape : Shape) -> Int {
  let r = match shape {
    Circle(r) => 3 * r * r
    Square(s) => s * s
    Rect(w~, h~) => w * h
    Named(s) => s.length()
    Empty => 0
  }
  r + 1 //@area
}

///|
fn sum(xs : Array[Int], f : (Int) -> Int) -> Int {
  let mut total = 0
  for i, x in xs {
    let y = f(x)
    total += y + i //@sum
  }
  let last = total * 2
  total + last //@summed
}

///|
fn describe(p : Person, view : ArrayView[Int], text : StringView) -> String {
  let out = StringBuilder()
  out.write_string(p.name)
  for x in view {
    out.write_string(" \{x}")
  }
  let tag = p.tags[0]
  out.write_string(text.to_owned()) //@describe
  out.to_string() + tag
}

///|
#export_name("prospero_tool")
pub fn tool(n : Int) -> Int {
  let call = FixedArray::make(n, b'\x00') //@begin
  let neg = -42
  let unsigned = 4000000000U
  let big = 9007199254740993L
  let double = 2.5
  let float : Float = 0.1
  let yes = input(call, n) == n
  let char = 'é'
  let text = "héllo 🎲"
  let bytes = b"bytes"
  let array = [1, 2, 3]
  let names = ["a", "b"]
  let doubles = [0.5, 1.5]
  let fixed : FixedArray[UInt16] = [7, 8, 9]
  let point = { x: 1, y: 2 }
  let size = { w: 3, h: 4 }
  let circle = Circle(5)
  let rect = Rect(w=1, h=2)
  let named = Named("shape")
  let empty = Empty
  let somepoint : Point? = Some(point)
  let nopoint : Point? = None
  let bad : Result[Int, String] = Err("bad")
  let tuple = (1, "two", 3.5)
  let list = { value: 1, next: Some({ value: 2, next: None }) }
  let person = { name: "Ann", age: 30, tags: ["x", "y"], at: (1, "here") }
  let mut count = 0
  let add = fn(x : Int) {
    count += 1
    x + neg
  }
  let total = sum(array, add)
  let areas = area(circle) + area(Square(6)) + area(rect) + area(named) + area(empty)
  let out = describe(person, array[1:], text[1:4])
  let all = "\{total} \{areas} \{out} \{unsigned} \{big} \{double} \{float} \{char} \{text}"
  let more = "\{bytes.length()} \{names.length()} \{doubles.length()} \{fixed.length()} \{yes}"
  let rest = "\{point.x + point.y} \{size.w + size.h} \{person.age} \{somepoint is None} \{nopoint is None} \{bad is Ok(_)}"
  let encoded = @utf8.encode("\{all} \{more} \{rest} \{tuple.0} \{list.value} \{list.next is None}")
  if crashes(call) { //@values
    return primes[person.at.0 + n] //@crash
  }
  count - array.length() + reply(encoded, encoded.length())
}
