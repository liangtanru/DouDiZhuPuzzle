#include <iostream>
#include <vector>
#include <string>
#include <unordered_map>
#include <algorithm>
#include <chrono>
#include <set>
#include <map>
#include <emscripten/val.h>
#include <emscripten/bind.h>

using namespace std;
using namespace emscripten;

const int MIN_VAL = 3;
const int MAX_VAL = 17;
const int N_RANKS = 15;
const string RANKS = "3456789TJQKA2wW";

int char_to_val(char c) {
    switch(c) {
        case '3': return 3; case '4': return 4; case '5': return 5;
        case '6': return 6; case '7': return 7; case '8': return 8;
        case '9': return 9; case 't': case 'T': case '0': return 10;
        case 'j': case 'J': return 11; case 'q': case 'Q': return 12;
        case 'k': case 'K': return 13; case 'a': case 'A': return 14;
        case '2': return 15; case 'w': return 16; case 'W': return 17; 
        default: return -1;
    }
}

char val_to_char(int v) {
    if (v >= 3 && v <= 17) return RANKS[v - 3];
    return '?';
}

using Hand = uint64_t;

int get_count(Hand h, int r) { return (h >> ((r - 3) * 4)) & 0xF; }
Hand add_cards(Hand h, int r, int c) { return h + ((Hand)c << ((r - 3) * 4)); }
Hand sub_cards(Hand h, Hand cards) { return h - cards; }

int hand_size(Hand h) {
    int sum = 0;
    for (int i = 0; i < N_RANKS; ++i) sum += (h >> (i * 4)) & 0xF;
    return sum;
}

string hand_to_str(Hand h) {
    string s = "";
    for (int r = 3; r <= 17; ++r) {
        int c = get_count(h, r);
        for (int i = 0; i < c; ++i) s += val_to_char(r);
    }
    return s;
}

Hand str_to_hand(const string& str) {
    Hand h = 0;
    for (size_t i = 0; i < str.length(); ++i) {
        if (str[i] == '1' && i + 1 < str.length() && str[i+1] == '0') {
            h = add_cards(h, 10, 1);
            i++; 
            continue;
        }
        int v = char_to_val(str[i]);
        if (v != -1) h = add_cards(h, v, 1);
    }
    return h;
}

enum class Kind {
    Single, Pair, Triple, TripleSingle, TriplePair,
    Straight, PairStraight, Airplane, AirplaneSingle, AirplanePair,
    Bomb, Rocket, QuadSingle, QuadPair
};

string kind_to_str(Kind k) {
    switch(k) {
        case Kind::Single: return "Single"; case Kind::Pair: return "Pair";
        case Kind::Triple: return "Triple"; case Kind::TripleSingle: return "TripleSingle";
        case Kind::TriplePair: return "TriplePair"; case Kind::Straight: return "Straight";
        case Kind::PairStraight: return "PairStraight"; case Kind::Airplane: return "Airplane";
        case Kind::AirplaneSingle: return "AirplaneSingle"; case Kind::AirplanePair: return "AirplanePair";
        case Kind::Bomb: return "Bomb"; case Kind::Rocket: return "Rocket";
        case Kind::QuadSingle: return "QuadSingle"; case Kind::QuadPair: return "QuadPair";
        default: return "Unknown";
    }
}

struct Move {
    Kind kind; int main_val; int seq_len; Hand cards; int total;
    bool operator==(const Move& o) const {
        return kind == o.kind && main_val == o.main_val && seq_len == o.seq_len && cards == o.cards;
    }
    bool operator<(const Move& o) const {
        if (kind != o.kind) {
            if (kind == Kind::Rocket) return true;
            if (o.kind == Kind::Rocket) return false;
            if (kind == Kind::Bomb) return true;
            if (o.kind == Kind::Bomb) return false;
            return total > o.total;
        }
        if (total != o.total) return total > o.total;
        return main_val > o.main_val;
    }
};

void choose_k_cards(const vector<int>& pool, int k, int start_idx, vector<int>& current, set<Hand>& results) {
    if (k == 0) { Hand h = 0; for (int r : current) h = add_cards(h, r, 1); results.insert(h); return; }
    for (int i = start_idx; i <= (int)pool.size() - k; ++i) {
        current.push_back(pool[i]);
        choose_k_cards(pool, k - 1, i + 1, current, results);
        current.pop_back();
    }
}

vector<Move> gen_all_moves(Hand h) {
    vector<Move> moves;
    vector<int> singles, pairs, triples, bombs;
    for (int r = 3; r <= 17; ++r) {
        int c = get_count(h, r);
        if (c >= 1) singles.push_back(r);
        if (c >= 2) pairs.push_back(r);
        if (c >= 3) triples.push_back(r);
        if (c >= 4) bombs.push_back(r);
    }

    for (int r : singles) moves.push_back({Kind::Single, r, 1, add_cards(0, r, 1), 1});
    for (int r : pairs) moves.push_back({Kind::Pair, r, 1, add_cards(0, r, 2), 2});
    for (int r : triples) {
        Hand core = add_cards(0, r, 3);
        moves.push_back({Kind::Triple, r, 1, core, 3});
        for (int k : singles) if (k != r) moves.push_back({Kind::TripleSingle, r, 1, add_cards(core, k, 1), 4});
        for (int k : pairs) if (k != r) moves.push_back({Kind::TriplePair, r, 1, add_cards(core, k, 2), 5});
    }

    for (int r : bombs) moves.push_back({Kind::Bomb, r, 1, add_cards(0, r, 4), 4});
    if (get_count(h, 16) && get_count(h, 17)) moves.push_back({Kind::Rocket, 17, 1, add_cards(add_cards(0, 16, 1), 17, 1), 2});

    auto find_seqs = [&](const vector<int>& pool, int min_len, auto callback) {
        for (size_t i = 0; i < pool.size(); ++i) {
            int r = pool[i];
            if (r > 14) continue;
            size_t j = i;
            while (j + 1 < pool.size() && pool[j + 1] == pool[j] + 1 && pool[j + 1] <= 14) j++;
            for (int a = i; a <= j; ++a) {
                for (int b = a + min_len - 1; b <= j; ++b) {
                    vector<int> seq;
                    for (int x = a; x <= b; ++x) seq.push_back(pool[x]);
                    callback(seq);
                }
            }
            i = j;
        }
    };

    find_seqs(singles, 5, [&](const vector<int>& seq) {
        Hand c = 0; for (int r : seq) c = add_cards(c, r, 1);
        moves.push_back({Kind::Straight, seq.back(), (int)seq.size(), c, (int)seq.size()});
    });

    find_seqs(pairs, 3, [&](const vector<int>& seq) {
        Hand c = 0; for (int r : seq) c = add_cards(c, r, 2);
        moves.push_back({Kind::PairStraight, seq.back(), (int)seq.size(), c, (int)seq.size() * 2});
    });

    find_seqs(triples, 2, [&](const vector<int>& seq) {
        Hand core = 0; for (int r : seq) core = add_cards(core, r, 3);
        int len = seq.size();
        moves.push_back({Kind::Airplane, seq.back(), len, core, len * 3});

        vector<int> avail_singles;
        for (int r = 3; r <= 17; ++r) {
            if (find(seq.begin(), seq.end(), r) == seq.end()) {
                int count = get_count(h, r);
                for (int i = 0; i < count; ++i) avail_singles.push_back(r);
            }
        }
        set<Hand> single_kickers; vector<int> curr;
        choose_k_cards(avail_singles, len, 0, curr, single_kickers);
        for (Hand kicker : single_kickers) moves.push_back({Kind::AirplaneSingle, seq.back(), len, core + kicker, len * 4});

        vector<int> avail_pairs;
        for (int r : pairs) if (find(seq.begin(), seq.end(), r) == seq.end()) avail_pairs.push_back(r);
        set<Hand> pair_kickers; curr.clear();
        choose_k_cards(avail_pairs, len, 0, curr, pair_kickers); 
        for (Hand kicker_pts : pair_kickers) {
            Hand k = 0;
            for (int r = 3; r <= 17; ++r) if (get_count(kicker_pts, r)) k = add_cards(k, r, 2);
            moves.push_back({Kind::AirplanePair, seq.back(), len, core + k, len * 5});
        }
    });

    for (int r : bombs) {
        Hand core = add_cards(0, r, 4);
        vector<int> avail_singles;
        for (int x = 3; x <= 17; ++x) {
            if (x != r) {
                int c = get_count(h, x);
                for (int i = 0; i < c; ++i) avail_singles.push_back(x);
            }
        }
        set<Hand> single_kickers; vector<int> curr;
        choose_k_cards(avail_singles, 2, 0, curr, single_kickers);
        for (Hand k : single_kickers) moves.push_back({Kind::QuadSingle, r, 1, core + k, 6});

        vector<int> avail_pairs;
        for (int x : pairs) if (x != r) avail_pairs.push_back(x);
        set<Hand> pair_kickers; curr.clear();
        choose_k_cards(avail_pairs, 2, 0, curr, pair_kickers);
        for (Hand kicker_pts : pair_kickers) {
            Hand k = 0;
            for (int x = 3; x <= 17; ++x) if (get_count(kicker_pts, x)) k = add_cards(k, x, 2);
            moves.push_back({Kind::QuadPair, r, 1, core + k, 8});
        }
    }

    sort(moves.begin(), moves.end());
    return moves;
}

bool can_beat(const Move& m, const Move* last) {
    if (!last) return true;
    if (m.kind == Kind::Rocket) return true;
    if (last->kind == Kind::Rocket) return false;
    if (m.kind == Kind::Bomb) {
        if (last->kind == Kind::Bomb) return m.main_val > last->main_val;
        return true;
    }
    if (last->kind == Kind::Bomb) return false;
    return m.kind == last->kind && m.seq_len == last->seq_len && 
           m.total == last->total && m.main_val > last->main_val;
}

class Solver {
    struct StateKey {
        Hand h0, h1, h2; int turn; int last_move_id; int last_player;
        bool operator==(const StateKey& o) const {
            return h0 == o.h0 && h1 == o.h1 && h2 == o.h2 && 
                   turn == o.turn && last_move_id == o.last_move_id && last_player == o.last_player;
        }
    };

    struct StateHash {
        size_t operator()(const StateKey& k) const {
            size_t res = k.h0;
            res ^= (k.h1 << 13) | (k.h1 >> 51);
            res ^= (k.h2 << 29) | (k.h2 >> 35);
            res ^= (k.turn << 7) ^ (k.last_move_id << 17) ^ (k.last_player << 23);
            return res;
        }
    };

    enum HashFlag { EXACT, LOWERBOUND, UPPERBOUND };
    struct TTEntry { int score; HashFlag flag; };

    int num_players;
    unordered_map<Hand, vector<Move>> move_cache;
    unordered_map<StateKey, TTEntry, StateHash> solve_cache;
    long long nodes_evaluated = 0;

public:
    Solver(int players) : num_players(players) {}

    const vector<Move>& get_all_moves(Hand h) {
        auto it = move_cache.find(h);
        if (it != move_cache.end()) return it->second;
        move_cache[h] = gen_all_moves(h);
        return move_cache[h];
    }

    long long get_nodes() const { return nodes_evaluated; }

    int solve_ab(vector<Hand> hands, int turn, const Move* last_move, int last_player, int alpha, int beta, int depth) {
        nodes_evaluated++;
        
        if (hand_size(hands[0]) == 0) return 10000 - depth;
        for (int i = 1; i < num_players; ++i) {
            if (hand_size(hands[i]) == 0) return -10000 + depth;
        }

        int last_id = last_move ? (int)last_move->kind * 1000 + last_move->main_val * 10 + last_move->seq_len : -1;
        StateKey key = {hands[0], hands[1], num_players == 3 ? hands[2] : 0, turn, last_id, last_player};
        
        int original_alpha = alpha;
        auto it = solve_cache.find(key);
        if (it != solve_cache.end()) {
            TTEntry entry = it->second;
            if (entry.flag == EXACT) return entry.score;
            if (entry.flag == LOWERBOUND) alpha = max(alpha, entry.score);
            if (entry.flag == UPPERBOUND) beta = min(beta, entry.score);
            if (alpha >= beta) return entry.score;
        }

        const auto& all_m = get_all_moves(hands[turn]);
        vector<const Move*> actions;
        if (last_move) actions.push_back(nullptr);
        for (const auto& m : all_m) if (can_beat(m, last_move)) actions.push_back(&m);

        int best_score = (turn == 0) ? -20000 : 20000;

        for (const Move* action : actions) {
            vector<Hand> nhands = hands;
            int nturn = (turn + 1) % num_players;
            const Move* nlast = last_move;
            int nlast_player = last_player;

            if (action == nullptr) {
                if (nturn == last_player) nlast = nullptr;
            } else {
                nhands[turn] = sub_cards(nhands[turn], action->cards);
                nlast = action;
                nlast_player = turn;
            }

            int score = solve_ab(nhands, nturn, nlast, nlast_player, alpha, beta, depth + 1);

            if (turn == 0) {
                best_score = max(best_score, score);
                alpha = max(alpha, best_score);
                if (alpha >= beta) break;
            } else {
                best_score = min(best_score, score);
                beta = min(beta, best_score);
                if (alpha >= beta) break;
            }
        }

        TTEntry entry;
        entry.score = best_score;
        if (best_score <= original_alpha) entry.flag = UPPERBOUND;
        else if (best_score >= beta) entry.flag = LOWERBOUND;
        else entry.flag = EXACT;
        
        solve_cache[key] = entry;
        return best_score;
    }
};

// === 全域快取 (保留上一手狀態) ===
static Solver* g_solver = nullptr;
static int g_mode = -1;

void ensure_solver(int mode) {
    if (!g_solver || g_mode != mode) {
        if (g_solver) delete g_solver;
        g_solver = new Solver(mode);
        g_mode = mode;
    }
}

// 供前端手動清除快取釋放記憶體
void clear_cache_wasm() {
    if (g_solver) {
        delete g_solver;
        g_solver = nullptr;
    }
    g_mode = -1;
}

// === 導出函數 1：取得合法動作列表 ===
val get_candidates_wasm(int mode, std::string my, std::string opp1, std::string opp2, int turn, std::string last_cards, int last_player) {
    vector<Hand> hands = {str_to_hand(my), str_to_hand(opp1)};
    if (mode == 3) hands.push_back(str_to_hand(opp2));

    const Move* p_last = nullptr;
    Move lm;
    if (!last_cards.empty() && last_cards != "PASS") {
        Hand lh = str_to_hand(last_cards);
        bool found = false;
        for (auto& m : gen_all_moves(lh)) {
            if (m.cards == lh && m.total == hand_size(lh)) {
                lm = m; p_last = &lm; found = true; break;
            }
        }
        if (!found) {
            val err = val::object();
            err.set("error", val("場上上一手的牌型不合法"));
            return err;
        }
    }

    ensure_solver(mode);
    const auto& all_m = g_solver->get_all_moves(hands[turn]);
    
    val arr = val::array();
    if (p_last) {
        val obj = val::object();
        obj.set("kind", val("PASS"));
        obj.set("cards", val("PASS"));
        arr.call<void>("push", obj);
    }
    
    for (const auto& m : all_m) {
        if (can_beat(m, p_last)) {
            val obj = val::object();
            obj.set("kind", val(kind_to_str(m.kind)));
            obj.set("cards", val(hand_to_str(m.cards)));
            arr.call<void>("push", obj);
        }
    }
    return arr;
}

// === 導出函數 2：評估單一動作 ===
val eval_action_wasm(int mode, std::string my, std::string opp1, std::string opp2, int turn, std::string last_cards, int last_player, std::string action_cards) {
    vector<Hand> hands = {str_to_hand(my), str_to_hand(opp1)};
    if (mode == 3) hands.push_back(str_to_hand(opp2));

    const Move* p_last = nullptr;
    Move lm;
    if (!last_cards.empty() && last_cards != "PASS") {
        Hand lh = str_to_hand(last_cards);
        for (auto& m : gen_all_moves(lh)) {
            if (m.cards == lh && m.total == hand_size(lh)) { lm = m; p_last = &lm; break; }
        }
    }

    const Move* p_act = nullptr;
    Move act;
    if (action_cards != "PASS") {
        Hand ah = str_to_hand(action_cards);
        for (auto& m : gen_all_moves(ah)) {
            if (m.cards == ah && m.total == hand_size(ah)) { act = m; p_act = &act; break; }
        }
    }

    ensure_solver(mode);
    long long initial_nodes = g_solver->get_nodes();

    vector<Hand> nhands = hands;
    int nturn = (turn + 1) % mode;
    const Move* nlast = p_last;
    int nlast_player = last_player;

    if (p_act == nullptr) {
        if (nturn == last_player) nlast = nullptr;
    } else {
        nhands[turn] = sub_cards(nhands[turn], p_act->cards);
        nlast = p_act;
        nlast_player = turn;
    }

    int score = g_solver->solve_ab(nhands, nturn, nlast, nlast_player, -20000, 20000, 1);
    long long nodes_eval = g_solver->get_nodes() - initial_nodes;

    val ret = val::object();
    ret.set("is_win", val(score > 0));
    ret.set("plies", val(score > 0 ? 10000 - score : score + 10000));
    ret.set("nodes", val(static_cast<double>(nodes_eval)));
    return ret;
}

EMSCRIPTEN_BINDINGS(doudizhu_module) {
    emscripten::function("get_candidates_wasm", &get_candidates_wasm);
    emscripten::function("eval_action_wasm", &eval_action_wasm);
    emscripten::function("clear_cache_wasm", &clear_cache_wasm);
}