// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <algorithm>
#include <array>
#include <functional>
#include <utility>

namespace sfizz2 {

/**
 * @brief Plays notes with the letters of the computer keyboard
 *
 * The row of A has the white keys, and the one above has the black keys. The letters
 * are those of a US keyboard, whatever the user has: only their place matters.
 */
class ComputerKeyboard {
public:
    /// @param note plays a key, or stops it if the velocity is 0
    explicit ComputerKeyboard(std::function<void(int key, float velocity)> note)
        : note_(std::move(note))
    {
        held_.fill(-1);
    }

    /// @param letter in lower case
    /// @param repeat whether it was already down
    /// @return whether it does something
    bool press(char letter, bool repeat)
    {
        const int step = stepOf(letter);
        if (step < 0 && !isCommand(letter))
            return false;
        if (repeat)
            return true;
        if (step >= 0) {
            release(letter);
            held_[static_cast<size_t>(step)] = firstKey_ + step;
            note_(firstKey_ + step, static_cast<float>(velocity_) / 127.0f);
        } else if (letter == 'z' || letter == 'x') {
            firstKey_ = std::clamp(firstKey_ + (letter == 'x' ? 12 : -12), 0, kHighestFirstKey);
        } else {
            velocity_ = std::clamp(velocity_ + (letter == 'v' ? kVelocityStep : -kVelocityStep), 1, 127);
        }
        return true;
    }

    /// @return whether this letter does something
    bool release(char letter)
    {
        const int step = stepOf(letter);
        if (step >= 0)
            stop(static_cast<size_t>(step));
        return step >= 0 || isCommand(letter);
    }

    /// Such as when the window doesn't have the keyboard anymore
    void releaseAll()
    {
        for (size_t step = 0; step < held_.size(); ++step)
            stop(step);
    }

    int firstKey() const { return firstKey_; } // of the letter A
    int velocity() const { return velocity_; } // up to 127

private:
    static constexpr char kLetters[] = "awsedftgyhujkolp"; // in the order of the notes
    static constexpr size_t kNumKeys = sizeof(kLetters) - 1;
    static constexpr int kHighestFirstKey = 108;
    static constexpr int kVelocityStep = 20;

    static int stepOf(char letter)
    {
        const char* const end = kLetters + kNumKeys;
        const char* const it = std::find(kLetters, end, letter);
        return it != end ? static_cast<int>(it - kLetters) : -1;
    }
    static bool isCommand(char letter) { return letter == 'z' || letter == 'x' || letter == 'c' || letter == 'v'; }

    void stop(size_t step)
    {
        const int key = std::exchange(held_[step], -1);
        if (key >= 0)
            note_(key, 0.0f);
    }

    const std::function<void(int, float)> note_;
    std::array<int, kNumKeys> held_; // what each letter plays, since the octave can change meanwhile, or -1
    int firstKey_ = 60;
    int velocity_ = 100;
};

} // namespace sfizz2
