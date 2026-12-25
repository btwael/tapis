//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int array[N];
  unsigned int left, right;
  assume(left < N && right < N);
  int value;
  //*-- computation
  int before = 0;
  for(unsigned int i = 0; i < N; i++) {
    if(array[i] == value) {
      before++;
    }
  }

  int tmp = array[left];
  array[left] = array[right];
  array[right] = tmp;

  int after = 0;
  for(unsigned int i = 0; i < N; i++) {
    if(array[i] == value) {
      after++;
    }
  }
  //*-- specification
  assert(before == after);

  return 0;
}
