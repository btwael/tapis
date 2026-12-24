//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

bool find(int array[], int v, unsigned int i, unsigned int N) {
  if(i == N) {
    return false;
  }
  if(array[i] == v) {
    return true;
  }
  return find(array, v, i + 1, N);
}

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int array[N];
  int v;
  //*-- computation
  bool found = find(array, v, 0, N);
  //*-- specification
  assert_exp("(=> (not found) (forall ((k Int)) (=> (and (<= 0 k) (< k N)) (not (= ([] array k) v)))))");
  assert_exp("(=> found (exists ((j Int)) (and (<= 0 j) (< j N) (= ([] array j) v))))");

  return 0;
}
