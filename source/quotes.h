#pragma once

#include "text.h"

// 10 quotations from the 20th and 21st centuries, each as Wikiquote gives
// it (en.wikiquote.org, the speaker's page, December 2026), dashes written
// "--" as the font is ASCII, then the speaker. Paragraphs are separated
// by newlines; the text screen wraps the words to fit the line. A few are
// set in the other built-in styles (TEXT_STYLE) to show them off.

const char quotes[] =
    TEXT_MARK_PROPORTIONAL
    TEXT_STYLE(2) "The only thing we have to fear is fear itself --Franklin D. Roosevelt\n"
    TEXT_STYLE(0) "The energy, the faith, the devotion which we bring to this endeavor will light our country and all who serve it -- and the glow from that fire can truly light the world. And so, my fellow Americans: ask not what your country can do for you -- ask what you can do for your country. My fellow citizens of the world: ask not what America will do for you, but what together we can do for the freedom of man. --John F. Kennedy\n"
    "Let us not wallow in the valley of despair. I say to you today, my friends, that in spite of the difficulties and frustrations of the moment, I still have a dream. It is a dream deeply rooted in the American dream. I have a dream that one day this nation will rise up and live out the true meaning of its creed: \"We hold these truths to be self-evident: that all men are created equal.\" I have a dream that one day on the red hills of Georgia the sons of former slaves and the sons of former slaveowners will be able to sit down together at a table of brotherhood. I have a dream that one day even the state of Mississippi, a state, sweltering with the heat of injustice, sweltering with the heat of oppression, will be transformed into an oasis of freedom and justice. I have a dream that my four little children will one day live in a nation where they will not be judged by the color of their skin but by the content of their character. I have a dream today. --Martin Luther King Jr.\n"
    TEXT_STYLE(4) "Never in the field of human conflict was so much owed by so many to so few. --Winston Churchill\n"
    TEXT_STYLE(3) "That's one small step for [a] man, one giant leap for mankind. --Neil Armstrong\n"
    TEXT_STYLE(0) "I am enough of an artist to draw freely upon my imagination. Imagination is more important than knowledge. Knowledge is limited. Imagination encircles the world. --Albert Einstein\n"
    "No one can make you feel inferior without your consent. --Eleanor Roosevelt\n"
    "Stay hungry, stay foolish. --Steve Jobs\n"
    "The best way to predict the future is to invent it. --Alan Kay\n"
    "During my lifetime I have dedicated myself to this struggle of the African people. I have fought against white domination, and I have fought against black domination. I have cherished the ideal of a democratic and free society in which all persons will live together in harmony and with equal opportunities. It is an ideal which I hope to live for. But, my lord, if needs be, it is an ideal for which I am prepared to die. --Nelson Mandela";
