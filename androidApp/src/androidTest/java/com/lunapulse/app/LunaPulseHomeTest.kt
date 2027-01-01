package com.lunapulse.app

import androidx.compose.ui.test.assertExists
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.test.ext.junit.runners.AndroidJUnit4
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith

@RunWith(AndroidJUnit4::class)
class LunaPulseHomeTest {
    @get:Rule
    val composeRule = createAndroidComposeRule<MainActivity>()

    @Test
    fun homeShowsCatalogSections() {
        composeRule.onNodeWithText("Trending Anime").assertExists()
        composeRule.onNodeWithText("Continue Watching").assertExists()
    }

    @Test
    fun browseOpensAniListSearch() {
        composeRule.onNodeWithText("Browse").performClick()
        composeRule.onNodeWithText("Search anime").assertExists()
    }

    @Test
    fun profileNavigationOpensProfilePlaceholder() {
        composeRule.onNodeWithText("Profile").performClick()
        composeRule.onNodeWithText("Profile is coming soon").assertExists()
    }
}
