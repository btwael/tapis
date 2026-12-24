//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int array[N];
  int v;
  //*-- computation
  bool found = false;
  unsigned int i = 0;
  while(i < N) {
    if(array[i] == v) {
      found = true;
    }
    i++;
  }
  //*-- specification
  assert_exp("(=> (not found) (forall ((k Int)) (=> (and (<= 0 k) (< k N)) (not (= ([] array k) v)))))");
  assert_exp("(=> found (exists ((j Int)) (and (<= 0 j) (< j N) (= ([] array j) v))))");

  return 0;
}
