package org.cpts422;

import com.microsoft.playwright.*;
import com.microsoft.playwright.options.AriaRole;
import com.microsoft.playwright.options.SelectOption;
import org.junit.jupiter.api.*;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.CsvSource;

import java.math.BigDecimal;
import java.math.RoundingMode;
import java.util.ArrayList;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

import static com.microsoft.playwright.assertions.PlaywrightAssertions.assertThat;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

public class SauceDemoTest {
    static final String BASE_URL = "https://www.saucedemo.com";
    static final String PASSWORD = "secret_sauce";
    static final String BACKPACK = "Sauce Labs Backpack";
    static final String BIKE_LIGHT = "Sauce Labs Bike Light";
    // A product price such as "$29.99" (the only text on the products page that looks like this)
    static final Pattern PRICE_TEXT = Pattern.compile("^\\$\\d+\\.\\d{2}$");

    static Playwright playwright;
    static Browser browser;
    BrowserContext context;
    Page page;

    @BeforeAll
    static void launchBrowser() {
        playwright = Playwright.create();
        browser = playwright.chromium().launch(new BrowserType.LaunchOptions().setHeadless(false).setSlowMo(250));  // 250ms
    }

    // Fresh context + page per test, always starting at the login page
    @BeforeEach
    void createContextPage() {
        context = browser.newContext();
        page = context.newPage();
        page.navigate(BASE_URL);
    }

    @AfterEach
    void closeContext() {
        context.close();
    }

    @AfterAll
    static void closeBrowser() {
        browser.close();
        playwright.close();
    }

    // ---------- helpers ----------

    void tryLogin(String username, String password) {
        page.getByPlaceholder("Username").fill(username);
        page.getByPlaceholder("Password").fill(password);
        page.getByRole(AriaRole.BUTTON, new Page.GetByRoleOptions().setName("Login")).click();
    }

    void loginAsStandardUser() {
        tryLogin("standard_user", PASSWORD);
        assertThat(page).hasURL(BASE_URL + "/inventory.html");
    }

    // The product card has no role, label or text of its own, so a CSS locator is the only way to scope to one product.
    Locator productCard(String productName) {
        return page.locator("[data-test='inventory-item']")
                .filter(new Locator.FilterOptions().setHasText(productName));
    }

    void addToCart(String productName) {
        productCard(productName)
                .getByRole(AriaRole.BUTTON, new Locator.GetByRoleOptions().setName("Add to cart"))
                .click();
    }

    // The badge is a bare <span> with no role, label or text we can target, so CSS is needed.
    Locator cartBadge() {
        return page.locator("[data-test='shopping-cart-badge']");
    }

    // The cart icon is a link without any accessible name or text, so CSS is needed.
    Locator cartIcon() {
        return page.locator("[data-test='shopping-cart-link']");
    }

    Locator itemName(String productName) {
        return page.getByText(productName, new Page.GetByTextOptions().setExact(true));
    }

    BigDecimal parseMoney(String text) {
        Matcher m = Pattern.compile("\\$(\\d+\\.\\d{2})").matcher(text);
        assertTrue(m.find(), "No money amount found in: " + text);
        return new BigDecimal(m.group(1));
    }

    BigDecimal priceOf(String productName) {
        return parseMoney(productCard(productName).getByText(PRICE_TEXT).innerText());
    }

    // ---------- tests ----------

    @Test
    @DisplayName("T1: Customer buys two items and sees the correct total")
    void T1_customerBuysTwoItemsAndSeesCorrectTotal() {
        loginAsStandardUser();

        BigDecimal backpackPrice = priceOf(BACKPACK);
        BigDecimal bikeLightPrice = priceOf(BIKE_LIGHT);
        addToCart(BACKPACK);
        addToCart(BIKE_LIGHT);

        assertThat(cartBadge()).hasText("2");
        cartIcon().click();
        assertThat(page).hasURL(BASE_URL + "/cart.html");
        assertThat(itemName(BACKPACK)).isVisible();
        assertThat(itemName(BIKE_LIGHT)).isVisible();

        page.getByRole(AriaRole.BUTTON, new Page.GetByRoleOptions().setName("Checkout")).click();
        page.getByPlaceholder("First Name").fill("Ada");
        page.getByPlaceholder("Last Name").fill("Lovelace");
        page.getByPlaceholder("Zip/Postal Code").fill("99004");
        page.getByRole(AriaRole.BUTTON, new Page.GetByRoleOptions().setName("Continue")).click();
        assertThat(page).hasURL(BASE_URL + "/checkout-step-two.html");

        BigDecimal expectedItemTotal = backpackPrice.add(bikeLightPrice);
        BigDecimal expectedTax = expectedItemTotal.multiply(new BigDecimal("0.08")).setScale(2, RoundingMode.HALF_UP);
        BigDecimal expectedTotal = expectedItemTotal.add(expectedTax);

        Locator itemTotalLabel = page.getByText(Pattern.compile("^Item total: \\$"));
        Locator taxLabel = page.getByText(Pattern.compile("^Tax: \\$"));
        Locator totalLabel = page.getByText(Pattern.compile("^Total: \\$"));
        assertThat(itemTotalLabel).isVisible();
        assertEquals(0, expectedItemTotal.compareTo(parseMoney(itemTotalLabel.innerText())), "item total");
        assertEquals(0, expectedTax.compareTo(parseMoney(taxLabel.innerText())), "tax");
        assertEquals(0, expectedTotal.compareTo(parseMoney(totalLabel.innerText())), "total");

        page.getByRole(AriaRole.BUTTON, new Page.GetByRoleOptions().setName("Finish")).click();
        assertThat(page.getByRole(AriaRole.HEADING, new Page.GetByRoleOptions().setName("Thank you for your order!")))
                .isVisible();
        assertThat(cartIcon()).isVisible();
        assertThat(cartIcon()).isEmpty();
        assertThat(cartBadge()).hasCount(0);
    }

    @ParameterizedTest(name = "[{index}] user=''{0}'' -> {2}")
    @CsvSource({
            "locked_out_user, secret_sauce, 'Sorry, this user has been locked out.'",
            "standard_user, wrong_password, 'Username and password do not match any user in this service'",
            "'', secret_sauce, 'Username is required'"
    })
    @DisplayName("T2: Rejected logins show the matching error and stay on the login page")
    void T2_rejectedLoginsShowMatchingError(String username, String password, String expectedError) {
        tryLogin(username, password);

        assertThat(page).hasURL(BASE_URL + "/");
        assertThat(page.getByPlaceholder("Username")).isVisible();
        assertThat(page.getByText(expectedError)).isVisible();
    }

    @Test
    @DisplayName("T3: Removing an item from the cart keeps only the other item")
    void T3_removingItemFromCartKeepsOtherItem() {
        loginAsStandardUser();
        addToCart(BACKPACK);
        addToCart(BIKE_LIGHT);
        cartIcon().click();
        assertThat(page).hasURL(BASE_URL + "/cart.html");
        assertThat(cartBadge()).hasText("2");

        productCard(BIKE_LIGHT)
                .getByRole(AriaRole.BUTTON, new Locator.GetByRoleOptions().setName("Remove"))
                .click();

        assertThat(cartBadge()).hasText("1");
        assertThat(itemName(BIKE_LIGHT)).hasCount(0);
        assertThat(itemName(BACKPACK)).isVisible();
    }

    @ParameterizedTest(name = "[{index}] missing: {3}")
    @CsvSource({
            "'', Lovelace, 99004, 'First Name is required'",
            "Ada, '', 99004, 'Last Name is required'",
            "Ada, Lovelace, '', 'Postal Code is required'"
    })
    @DisplayName("T4: Checkout information is required")
    void T4_checkoutInformationIsRequired(String firstName, String lastName, String postalCode, String expectedError) {
        loginAsStandardUser();
        addToCart(BACKPACK);
        cartIcon().click();
        page.getByRole(AriaRole.BUTTON, new Page.GetByRoleOptions().setName("Checkout")).click();
        assertThat(page).hasURL(BASE_URL + "/checkout-step-one.html");

        page.getByPlaceholder("First Name").fill(firstName);
        page.getByPlaceholder("Last Name").fill(lastName);
        page.getByPlaceholder("Zip/Postal Code").fill(postalCode);
        page.getByRole(AriaRole.BUTTON, new Page.GetByRoleOptions().setName("Continue")).click();

        assertThat(page).hasURL(BASE_URL + "/checkout-step-one.html");
        assertThat(page.getByText(expectedError)).isVisible();
    }

    @Test
    @DisplayName("T5: Sorting products by price low to high orders every price")
    void T5_sortingByPriceLowToHighOrdersAllPrices() {
        loginAsStandardUser();

        // The sort dropdown has no accessible name, but it is the only combobox on the page.
        Locator sortDropdown = page.getByRole(AriaRole.COMBOBOX);
        sortDropdown.selectOption(new SelectOption().setLabel("Price (low to high)"));

        assertThat(sortDropdown).hasValue("lohi");
        List<BigDecimal> prices = new ArrayList<>();
        for (String text : page.getByText(PRICE_TEXT).allInnerTexts()) {
            prices.add(parseMoney(text));
        }
        assertEquals(6, prices.size(), "all six products should show a price");
        for (int i = 1; i < prices.size(); i++) {
            assertTrue(prices.get(i - 1).compareTo(prices.get(i)) <= 0,
                    "Prices out of order at position " + i + ": " + prices);
        }
    }

    @Test
    @DisplayName("T6: Logging out shows login page and blocks direct access to products")
    void T6_loggingOutBlocksDirectAccessToProducts() {
        loginAsStandardUser();

        page.getByRole(AriaRole.BUTTON, new Page.GetByRoleOptions().setName("Open Menu")).click();
        page.getByRole(AriaRole.BUTTON, new Page.GetByRoleOptions().setName("Logout")).click();

        assertThat(page).hasURL(BASE_URL + "/");
        assertThat(page.getByRole(AriaRole.BUTTON, new Page.GetByRoleOptions().setName("Login"))).isVisible();

        page.navigate(BASE_URL + "/inventory.html");

        assertThat(page).hasURL(BASE_URL + "/");
        assertThat(page.getByText("You can only access '/inventory.html' when you are logged in."))
                .isVisible();
    }
}
