//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  int N;
  assume(N > 0);
  int array[N];
  int value;
  //*-- computation
  int matches = 0;
  for(int i = 0; i < N; i++) {
    if(array[i] == value) {
      matches++;
      break;
    }
  }
  //*-- specification
  assert_exp("(= matches (count array 0 N value))");

  return 0;
}
